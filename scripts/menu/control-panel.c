#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <limits.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

enum { WIDTH = 640, HEIGHT = 480, UPDATE_MS = 2000, HOLD_MS = 750,
       SLIDER_LEFT = 109, SLIDER_WIDTH = 422, SLIDER_THUMB = 8, TOUCH_SLOTS = 32 };
static const char card[] = "/dev/dri/card0";
static const char clients[] = "/sys/kernel/debug/dri/0/clients";
static const char gpu_load[] = "/sys/class/misc/mali0/device/utilisation";

struct buffer {
    uint32_t fb, handle, pitch;
    uint64_t map_offset;
    size_t size;
    uint32_t *pixels;
};

struct overlay {
    int pid, owner_fd, front;
    uint32_t plane, crtc;
    uint32_t zpos_property;
    uint64_t original_zpos, panel_zpos;
    struct buffer buffers[2];
};

struct panel {
    struct overlay layer;
    int button, touch, touch_x, touch_y;
    struct input_absinfo range_x, range_y, mt_x, mt_y;
    int mt_slot, mt_count, primary_slot;
    int upper, lower;
    int usage[3];
    unsigned long long cpu_total, cpu_idle;
    bool requested, blanked, touch_grabbed, touch_down, touch_tap, touch_sync_lost;
    char display[PATH_MAX], levels[PATH_MAX], saved_levels[PATH_MAX], state[PATH_MAX];
    FT_Face font;
};

static long long now_ms(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (long long)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

static int find_input(const char *name)
{
    for (int index = 0; index < 32; index++) {
        char path[64], reported[128] = {0};
        snprintf(path, sizeof(path), "/dev/input/event%d", index);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        if (ioctl(fd, EVIOCGNAME(sizeof(reported)), reported) >= 0 && strcmp(name, reported) == 0)
            return fd;
        close(fd);
    }
    return -1;
}

static int duplicate_card(int pid, int remote_fd)
{
    int pidfd = syscall(SYS_pidfd_open, pid, 0);
    if (pidfd < 0)
        return -1;
    int fd = syscall(SYS_pidfd_getfd, pidfd, remote_fd, 0);
    close(pidfd);
    if (fd >= 0) {
        struct stat borrowed, device;
        if (fstat(fd, &borrowed) || stat(card, &device) ||
            !S_ISCHR(borrowed.st_mode) || borrowed.st_rdev != device.st_rdev) {
            close(fd);
            return -1;
        }
    }
    return fd;
}

static int master_pid(void)
{
    FILE *file = fopen(clients, "re");
    if (!file)
        return 0;
    char line[256], master;
    int pid, result = 0;
    while (fgets(line, sizeof(line), file)) {
        if (sscanf(line, "%*s %d %*d %c", &pid, &master) == 2 && master == 'y') {
            result = pid;
            break;
        }
    }
    fclose(file);
    if (!result)
        return 0;

    /* DRM records the opening thread. pidfd_open on Linux 6.1 needs its leader. */
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/status", result);
    file = fopen(path, "re");
    if (!file)
        return 0;
    result = 0;
    while (fgets(line, sizeof(line), file))
        if (sscanf(line, "Tgid: %d", &result) == 1)
            break;
    fclose(file);
    return result;
}

static int borrow_master(int pid, int *remote_fd)
{
    char dir[64], target[PATH_MAX];
    snprintf(dir, sizeof(dir), "/proc/%d/fd", pid);
    DIR *files = opendir(dir);
    if (!files)
        return -1;
    int fd = -1;
    struct dirent *entry;
    while ((entry = readdir(files))) {
        char *end;
        long index = strtol(entry->d_name, &end, 10);
        if (*end || index < 0 || index > INT_MAX)
            continue;
        ssize_t length = readlinkat(dirfd(files), entry->d_name, target, sizeof(target));
        if (length != (ssize_t)strlen(card) || memcmp(target, card, (size_t)length))
            continue;
        fd = duplicate_card(pid, (int)index);
        if (fd >= 0 && drmIsMaster(fd)) {
            *remote_fd = (int)index;
            break;
        }
        if (fd >= 0)
            close(fd);
        fd = -1;
    }
    closedir(files);
    return fd;
}

static uint64_t property(int fd, uint32_t plane, const char *name,
                         uint32_t *writable_id, uint64_t *maximum)
{
    uint64_t value = UINT64_MAX;
    drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(fd, plane, DRM_MODE_OBJECT_PLANE);
    if (!props)
        return value;
    for (uint32_t i = 0; i < props->count_props; i++) {
        drmModePropertyPtr prop = drmModeGetProperty(fd, props->props[i]);
        if (prop && strcmp(prop->name, name) == 0) {
            value = props->prop_values[i];
            if (writable_id && maximum && (prop->flags & DRM_MODE_PROP_RANGE) &&
                !(prop->flags & DRM_MODE_PROP_IMMUTABLE) && prop->count_values == 2) {
                *writable_id = prop->prop_id;
                *maximum = prop->values[1];
            }
        }
        drmModeFreeProperty(prop);
        if (value != UINT64_MAX)
            break;
    }
    drmModeFreeObjectProperties(props);
    return value;
}

static uint32_t lower_crtc(int fd, const drmModeRes *res)
{
    uint32_t crtc = 0;
    for (int i = 0; i < res->count_connectors; i++) {
        drmModeConnectorPtr conn = drmModeGetConnectorCurrent(fd, res->connectors[i]);
        if (conn && conn->connector_type == DRM_MODE_CONNECTOR_DSI && conn->connector_type_id == 2) {
            drmModeEncoderPtr enc = drmModeGetEncoder(fd, conn->encoder_id);
            if (enc) {
                crtc = enc->crtc_id;
                drmModeFreeEncoder(enc);
            }
        }
        drmModeFreeConnector(conn);
    }
    return crtc;
}

static int prepare_melonds(void)
{
    /* The dual-LCD RetroArch backend uses an overlay on DSI-2. Release the
       lower primary left by the boot splash before RetroArch opens card0. */
    int fd = open(card, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return 1;
    int result = 1;
    if (drmIsMaster(fd) && drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) == 0) {
        drmModeResPtr res = drmModeGetResources(fd);
        drmModePlaneResPtr planes = drmModeGetPlaneResources(fd);
        uint32_t crtc = res ? lower_crtc(fd, res) : 0;
        if (crtc && planes) {
            result = 0;
            for (uint32_t i = 0; i < planes->count_planes; i++) {
                drmModePlanePtr plane = drmModeGetPlane(fd, planes->planes[i]);
                if (plane && plane->crtc_id == crtc && plane->fb_id &&
                    property(fd, plane->plane_id, "type", NULL, NULL) == DRM_PLANE_TYPE_PRIMARY)
                    result = drmModeSetPlane(fd, plane->plane_id, crtc, 0, 0, 0, 0,
                                             0, 0, 0, 0, 0, 0) != 0;
                drmModeFreePlane(plane);
            }
        }
        drmModeFreePlaneResources(planes);
        drmModeFreeResources(res);
    }
    close(fd);
    return result;
}

static bool find_plane(int fd, struct overlay *layer)
{
    drmModeResPtr res = drmModeGetResources(fd);
    if (!res)
        return false;
    layer->crtc = lower_crtc(fd, res);
    unsigned mask = 0;
    for (int i = 0; i < res->count_crtcs && i < 32; i++)
        if (res->crtcs[i] == layer->crtc)
            mask = 1U << i;
    drmModeFreeResources(res);
    if (!mask)
        return false;

    drmModePlaneResPtr planes = drmModeGetPlaneResources(fd);
    if (!planes)
        return false;
    uint64_t occupied_zpos = 0, highest = 0;
    bool occupied = false;
    for (uint32_t i = 0; i < planes->count_planes; i++) {
        drmModePlanePtr plane = drmModeGetPlane(fd, planes->planes[i]);
        if (plane && plane->crtc_id == layer->crtc && plane->fb_id) {
            uint64_t z = property(fd, plane->plane_id, "zpos", NULL, NULL);
            if (z != UINT64_MAX && (!occupied || z > occupied_zpos))
                occupied_zpos = z;
            occupied = true;
        }
        drmModeFreePlane(plane);
    }
    uint32_t primary = 0, primary_zpos = 0;
    uint64_t original_zpos = 0;
    for (uint32_t i = 0; i < planes->count_planes; i++) {
        drmModePlanePtr plane = drmModeGetPlane(fd, planes->planes[i]);
        bool linear_rgb = false;
        if (plane && !plane->crtc_id && (plane->possible_crtcs & mask)) {
            for (uint32_t j = 0; j < plane->count_formats; j++)
                if (plane->formats[j] == DRM_FORMAT_XRGB8888) {
                    linear_rgb = true;
                    break;
                }
        }
        if (linear_rgb) {
            uint32_t zpos = 0;
            uint64_t maximum = 0;
            uint64_t type = property(fd, plane->plane_id, "type", NULL, NULL);
            uint64_t z = property(fd, plane->plane_id, "zpos", &zpos, &maximum);
            if (type == DRM_PLANE_TYPE_OVERLAY && (!occupied || (z != UINT64_MAX && z > occupied_zpos)) &&
                (!layer->plane || (z != UINT64_MAX && z > highest))) {
                layer->plane = plane->plane_id;
                highest = z == UINT64_MAX ? 0 : z;
            } else if (type == DRM_PLANE_TYPE_PRIMARY && zpos && maximum > occupied_zpos) {
                primary = plane->plane_id;
                primary_zpos = zpos;
                original_zpos = z;
            }
        }
        drmModeFreePlane(plane);
    }
    drmModeFreePlaneResources(planes);
    /* RetroArch's dual-LCD path puts the game on the lower overlay plane. */
    if (!layer->plane && primary) {
        layer->plane = primary;
        layer->zpos_property = primary_zpos;
        layer->original_zpos = original_zpos;
        layer->panel_zpos = occupied_zpos + 1;
    }
    return layer->plane != 0;
}

static bool allocate_buffer(int fd, struct buffer *b)
{
    struct drm_mode_create_dumb create = { .width = WIDTH, .height = HEIGHT, .bpp = 32 };
    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &create))
        return false;
    b->handle = create.handle;
    b->size = create.size;
    b->pitch = create.pitch;
    struct drm_mode_map_dumb map = { .handle = b->handle };
    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map)) {
        struct drm_mode_destroy_dumb destroy = { .handle = b->handle };
        drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        b->handle = 0;
        return false;
    }
    b->map_offset = map.offset;
    void *memory = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
    if (memory == MAP_FAILED)
        return false;
    b->pixels = memory;
    uint32_t handles[4] = { b->handle }, pitches[4] = { b->pitch }, offsets[4] = {0};
    return drmModeAddFB2(fd, WIDTH, HEIGHT, DRM_FORMAT_XRGB8888,
                         handles, pitches, offsets, &b->fb, 0) == 0;
}

static bool owns_buffer(int fd, const struct buffer *b)
{
    if (fd < 0 || !b->handle)
        return false;
    /* An application can reopen card0 on the same descriptor during a hand-off. */
    struct drm_mode_map_dumb map = { .handle = b->handle };
    return drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map) == 0 && map.offset == b->map_offset;
}

static void release_overlay(struct overlay *layer)
{
    if (!layer->pid)
        return;
    int fd = duplicate_card(layer->pid, layer->owner_fd);
    if (layer->front >= 0 && owns_buffer(fd, &layer->buffers[layer->front]) && drmIsMaster(fd)) {
        drmModePlanePtr plane = drmModeGetPlane(fd, layer->plane);
        if (plane && plane->fb_id == layer->buffers[layer->front].fb &&
            drmModeSetPlane(fd, layer->plane, layer->crtc, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0) == 0 &&
            layer->zpos_property)
            drmModeObjectSetProperty(fd, layer->plane, DRM_MODE_OBJECT_PLANE,
                                     layer->zpos_property, layer->original_zpos);
        drmModeFreePlane(plane);
    }
    for (int i = 0; i < 2; i++) {
        struct buffer *b = &layer->buffers[i];
        if (owns_buffer(fd, b)) {
            if (b->fb)
                drmModeRmFB(fd, b->fb);
            struct drm_mode_destroy_dumb destroy = { .handle = b->handle };
            drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        }
        if (b->pixels)
            munmap(b->pixels, b->size);
    }
    if (fd >= 0)
        close(fd);
    *layer = (struct overlay){ .front = -1 };
}

static void rect(const struct buffer *b, int x, int y, int w, int h, uint32_t color)
{
    for (int row = y; row < y + h && row < HEIGHT; row++) {
        uint32_t *p = b->pixels + row * (b->pitch / sizeof(uint32_t));
        for (int col = x; col < x + w && col < WIDTH; col++)
            p[col] = color;
    }
}

static void label(const struct buffer *b, FT_Face font, int size, int x, int y, const char *s)
{
    FT_Set_Pixel_Sizes(font, 0, size);
    for (; *s; s++) {
        if (FT_Load_Char(font, (unsigned char)*s, FT_LOAD_RENDER))
            continue;
        FT_GlyphSlot glyph = font->glyph;
        for (unsigned row = 0; row < glyph->bitmap.rows; row++) {
            int py = y - glyph->bitmap_top + (int)row;
            if (py < 0 || py >= HEIGHT)
                continue;
            uint32_t *p = b->pixels + py * (b->pitch / sizeof(uint32_t));
            for (unsigned col = 0; col < glyph->bitmap.width; col++) {
                int px = x + glyph->bitmap_left + (int)col;
                if (px < 0 || px >= WIDTH)
                    continue;
                unsigned a = glyph->bitmap.buffer[row * glyph->bitmap.pitch + col];
                uint32_t bg = p[px], result = 0;
                for (unsigned shift = 0; shift < 24; shift += 8) {
                    unsigned value = ((bg >> shift) & 0xff) * (255 - a) + 244 * a;
                    result |= (value / 255) << shift;
                }
                p[px] = result;
            }
        }
        x += (int)(glyph->advance.x >> 6);
    }
}

static void sample_usage(struct panel *p)
{
    FILE *file = fopen("/proc/stat", "re");
    if (file) {
        unsigned long long us, ni, sy, idle, wa, irq, soft, steal;
        if (fscanf(file, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                   &us, &ni, &sy, &idle, &wa, &irq, &soft, &steal) == 8) {
            unsigned long long free_ticks = idle + wa;
            unsigned long long total = us + ni + sy + free_ticks + irq + soft + steal;
            if (p->cpu_total && total > p->cpu_total && free_ticks >= p->cpu_idle) {
                unsigned long long elapsed = total - p->cpu_total;
                unsigned long long free_delta = free_ticks - p->cpu_idle;
                p->usage[0] = free_delta <= elapsed ? (int)((elapsed - free_delta) * 100 / elapsed) : 0;
            }
            p->cpu_total = total;
            p->cpu_idle = free_ticks;
        }
        fclose(file);
    }

    file = fopen(gpu_load, "re");
    int load;
    p->usage[1] = -1;
    if (file) {
        if (fscanf(file, "%d", &load) == 1 && load >= 0 && load <= 100)
            p->usage[1] = load;
        fclose(file);
    }

    file = fopen("/proc/meminfo", "re");
    p->usage[2] = -1;
    if (file) {
        char line[128];
        unsigned long long total = 0, available;
        while (fgets(line, sizeof(line), file)) {
            if (sscanf(line, "MemTotal: %llu", &total) == 1)
                continue;
            if (sscanf(line, "MemAvailable: %llu", &available) == 1) {
                if (total && total >= available)
                    p->usage[2] = (int)((total - available) * 100 / total);
                break;
            }
        }
        fclose(file);
    }
}

static bool read_levels(struct panel *p)
{
    FILE *file = fopen(p->levels, "re");
    if (!file)
        file = fopen(p->saved_levels, "re");
    int upper, lower;
    bool changed = false;
    if (file) {
        if (fscanf(file, "%d %d", &upper, &lower) == 2 &&
            upper >= 1 && upper <= 20 && lower >= 1 && lower <= 20) {
            changed = p->upper != upper || p->lower != lower;
            p->upper = upper;
            p->lower = lower;
        }
        fclose(file);
    }
    return changed;
}

static int watch_levels(const char *directory)
{
    /* The display helper replaces levels with rename(2), so watch its directory. */
    (void)mkdir(directory, 0755);
    int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (fd >= 0 && inotify_add_watch(fd, directory, IN_MOVED_TO) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static bool levels_replaced(int fd)
{
    _Alignas(struct inotify_event) char buffer[4096];
    ssize_t length = read(fd, buffer, sizeof(buffer));
    bool replaced = false;
    for (ssize_t offset = 0; offset < length;) {
        const struct inotify_event *ev = (const void *)(buffer + offset);
        if ((ev->mask & IN_Q_OVERFLOW) ||
            ((ev->mask & IN_MOVED_TO) && ev->len && strcmp(ev->name, "levels") == 0))
            replaced = true;
        offset += sizeof(*ev) + ev->len;
    }
    return replaced;
}

static const int row_top[2] = {230, 330};

static void draw(const struct panel *p, const struct buffer *b)
{
    const uint32_t bg = 0x101821, tile = 0x1c2a38, accent = 0x5fd4bb, track = 0x324658;
    rect(b, 0, 0, WIDTH, HEIGHT, bg);
    label(b, p->font, 32, 36, 59, "Control Panel");
    const char *names[] = {"CPU", "GPU", "Memory"};
    for (int i = 0; i < 3; i++) {
        int x = 36 + i * 192, usage = p->usage[i];
        char value[16];
        rect(b, x, 85, 184, 113, tile);
        label(b, p->font, 21, x + 15, 115, names[i]);
        if (usage < 0)
            snprintf(value, sizeof(value), "--");
        else
            snprintf(value, sizeof(value), "%d%%", usage);
        label(b, p->font, 30, x + 15, 154, value);
        rect(b, x + 16, 175, 152, 5, track);
        if (usage > 0)
            rect(b, x + 16, 175, 152 * usage / 100, 5, accent);
    }
    for (int i = 0; i < 2; i++) {
        int y = row_top[i], level = i ? p->lower : p->upper;
        char value[16];
        label(b, p->font, 23, 36, y + 21, i ? "Lower brightness" : "Upper brightness");
        snprintf(value, sizeof(value), "%d / 20", level);
        label(b, p->font, 21, 523, y + 21, value);
        rect(b, 36, y + 31, 55, 52, tile);
        rect(b, 549, y + 31, 55, 52, tile);
        label(b, p->font, 28, 56, y + 65, "-");
        label(b, p->font, 28, 568, y + 65, "+");
        rect(b, SLIDER_LEFT, y + 52, SLIDER_WIDTH, 11, track);
        int fill = (level - 1) * (SLIDER_WIDTH - SLIDER_THUMB) / 19;
        rect(b, SLIDER_LEFT, y + 52, fill + SLIDER_THUMB / 2, 11, accent);
        rect(b, SLIDER_LEFT + fill, y + 46, SLIDER_THUMB, 23, accent);
    }
    label(b, p->font, 18, 36, 457, "Hold Control to turn off the lower screen");
}

static bool show(struct panel *p)
{
    struct overlay *layer = &p->layer;
    int pid = master_pid(), remote_fd, fd = -1;
    if (layer->pid && layer->pid != pid)
        release_overlay(layer);
    if (!pid)
        return false;
    if (layer->pid) {
        fd = duplicate_card(pid, layer->owner_fd);
        if (fd >= 0 && (!drmIsMaster(fd) || !owns_buffer(fd, &layer->buffers[0]) ||
                       !owns_buffer(fd, &layer->buffers[1]))) {
            close(fd);
            fd = -1;
        }
        if (fd < 0)
            release_overlay(layer);
    }
    if (fd < 0) {
        fd = borrow_master(pid, &remote_fd);
        if (fd < 0)
            return false;
        layer->pid = pid;
        layer->owner_fd = remote_fd;
        if (!find_plane(fd, layer) ||
            !allocate_buffer(fd, &layer->buffers[0]) || !allocate_buffer(fd, &layer->buffers[1]))
            goto fail;
    }

    int next = layer->front == 0 ? 1 : 0;
    draw(p, &layer->buffers[next]);
    bool raise = layer->front < 0 && layer->zpos_property;
    if (raise && drmModeObjectSetProperty(fd, layer->plane, DRM_MODE_OBJECT_PLANE,
                                          layer->zpos_property, layer->panel_zpos))
        goto fail;
    if (drmModeSetPlane(fd, layer->plane, layer->crtc, layer->buffers[next].fb, 0,
                        0, 0, WIDTH, HEIGHT, 0, 0, WIDTH << 16, HEIGHT << 16)) {
        if (raise)
            drmModeObjectSetProperty(fd, layer->plane, DRM_MODE_OBJECT_PLANE,
                                     layer->zpos_property, layer->original_zpos);
        goto fail;
    }
    layer->front = next;
    close(fd);
    return true;

fail:
    close(fd);
    release_overlay(layer);
    return false;
}

static bool display_command(const struct panel *p, const char *action, int level)
{
    char value[12];
    snprintf(value, sizeof(value), "%d", level);
    pid_t child = fork();
    if (child == 0) {
        execl(p->display, p->display, action, level ? value : NULL, (char *)NULL);
        _exit(127);
    }
    if (child < 0)
        return false;
    int status;
    pid_t result;
    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    return result == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static void grab_touch(struct panel *p, bool wanted)
{
    if (p->touch < 0 || p->touch_grabbed == wanted)
        return;
    if (ioctl(p->touch, EVIOCGRAB, (int)wanted) == 0) {
        struct input_event ev;
        while (read(p->touch, &ev, sizeof(ev)) == sizeof(ev)) {}
        p->touch_grabbed = wanted;
        p->touch_down = p->touch_tap = false;
        p->primary_slot = -1;
        p->touch_sync_lost = false;
        if (wanted) {
            struct input_absinfo axis;
            if (p->mt_count && ioctl(p->touch, EVIOCGABS(ABS_MT_SLOT), &axis) == 0)
                p->mt_slot = axis.value;
            if (ioctl(p->touch, EVIOCGABS(ABS_X), &axis) == 0)
                p->touch_x = axis.value;
            if (ioctl(p->touch, EVIOCGABS(ABS_Y), &axis) == 0)
                p->touch_y = axis.value;
        }
    }
}

static int scale(int raw, struct input_absinfo range, int size)
{
    if (raw <= range.minimum)
        return 0;
    if (raw >= range.maximum)
        return size - 1;
    return (raw - range.minimum) * (size - 1) / (range.maximum - range.minimum);
}

static bool slot_axis(const struct panel *p, int axis, int *value)
{
    int slots[TOUCH_SLOTS + 1] = {axis};
    if (ioctl(p->touch, EVIOCGMTSLOTS((p->mt_count + 1) * sizeof(int)), slots))
        return false;
    *value = slots[p->primary_slot + 1];
    return true;
}

static bool tap_brightness(struct panel *p)
{
    int x = scale(p->touch_x, p->range_x, WIDTH);
    int y = scale(p->touch_y, p->range_y, HEIGHT);
    if (p->primary_slot >= 0) {
        int mt_x, mt_y;
        if (!slot_axis(p, ABS_MT_POSITION_X, &mt_x) || !slot_axis(p, ABS_MT_POSITION_Y, &mt_y))
            return false;
        x = scale(mt_x, p->mt_x, WIDTH);
        y = scale(mt_y, p->mt_y, HEIGHT);
    }
    for (int i = 0; i < 2; i++) {
        if (y < row_top[i] + 27 || y >= row_top[i] + 88)
            continue;
        int level = i ? p->lower : p->upper, next = level;
        if (x >= 36 && x < 91 && level > 1)
            next--;
        else if (x >= 549 && x < 604 && level < 20)
            next++;
        else if (x >= SLIDER_LEFT - 10 && x < SLIDER_LEFT + SLIDER_WIDTH + 10) {
            const int travel = SLIDER_WIDTH - SLIDER_THUMB;
            int offset = x - SLIDER_LEFT - SLIDER_THUMB / 2;
            if (offset < 0)
                offset = 0;
            if (offset > travel)
                offset = travel;
            next = 1 + (offset * 19 + travel / 2) / travel;
        }
        if (next == level || !display_command(p, i ? "lower" : "upper", next))
            return false;
        read_levels(p);
        return true;
    }
    return false;
}

static bool read_touch(struct panel *p)
{
    struct input_event ev;
    bool changed = false;
    while (read(p->touch, &ev, sizeof(ev)) == sizeof(ev)) {
        if (!p->requested || p->blanked)
            continue;
        if (ev.type == EV_SYN && ev.code == SYN_DROPPED) {
            p->touch_down = p->touch_tap = false;
            p->primary_slot = -1;
            p->touch_sync_lost = true;
        }
        if (p->touch_sync_lost) {
            if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                struct input_absinfo slot;
                if (p->mt_count && ioctl(p->touch, EVIOCGABS(ABS_MT_SLOT), &slot) == 0)
                    p->mt_slot = slot.value;
                p->touch_sync_lost = false;
            }
            continue;
        }
        if (p->mt_count && ev.type == EV_ABS && ev.code == ABS_MT_SLOT)
            p->mt_slot = ev.value;
        else if (p->mt_count && ev.type == EV_ABS && ev.code == ABS_MT_TRACKING_ID) {
            if (ev.value >= 0 && p->primary_slot < 0 &&
                p->mt_slot >= 0 && p->mt_slot < p->mt_count) {
                p->primary_slot = p->mt_slot;
                p->touch_tap = true;
            } else if (ev.value < 0 && p->mt_slot == p->primary_slot) {
                p->primary_slot = -1;
                p->touch_tap = false;
            }
        } else if (ev.type == EV_ABS && ev.code == ABS_X)
            p->touch_x = ev.value;
        else if (ev.type == EV_ABS && ev.code == ABS_Y)
            p->touch_y = ev.value;
        else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            if (p->primary_slot < 0)
                p->touch_tap = !p->touch_down && ev.value == 1;
            p->touch_down = ev.value != 0;
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT && p->touch_tap) {
            p->touch_tap = false;
            if (tap_brightness(p))
                changed = true;
        }
    }
    return changed;
}

static void update_state(const struct panel *p)
{
    FILE *file = fopen(p->state, "we");
    if (file) {
        fprintf(file, "visible=%d\nblanked=%d\nowner=%d\nplane=%u\n"
                      "cpu=%d\ngpu=%d\nmemory=%d\nupper=%d\nlower=%d\n",
                p->layer.front >= 0, p->blanked, p->layer.pid, p->layer.plane,
                p->usage[0], p->usage[1], p->usage[2], p->upper, p->lower);
        fclose(file);
    }
}

static void control(struct panel *p, bool held)
{
    if (p->blanked) {
        if (!display_command(p, "lower-on", 0))
            return;
        p->blanked = false;
    } else if (held) {
        if (!display_command(p, "lower-off", 0))
            return;
        p->blanked = true;
        p->requested = false;
    } else {
        p->requested = !p->requested;
        if (p->requested) {
            p->cpu_total = 0;
            p->usage[0] = -1;
        }
    }
    if (!p->requested)
        release_overlay(&p->layer);
    grab_touch(p, p->blanked);
    update_state(p);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--prepare-melonds") == 0)
        return prepare_melonds();
    if (argc != 1)
        return 2;
    const char *root = getenv("PLUMOS_ROOT");
    const char *run = getenv("PLUMOS_RUNTIME_ROOT");
    if (!root || !run)
        return 2;
    struct panel p = { .layer.front = -1, .primary_slot = -1,
                       .upper = 1, .lower = 1, .usage = {-1,-1,-1} };
    char font_path[PATH_MAX], display_dir[PATH_MAX], off[PATH_MAX];
    if (snprintf(font_path, sizeof(font_path), "%s/fonts/default.otf", root) >= (int)sizeof(font_path) ||
        snprintf(p.display, sizeof(p.display), "%s/bin/plumos-display-control", root) >= (int)sizeof(p.display) ||
        snprintf(display_dir, sizeof(display_dir), "%s/display", run) >= (int)sizeof(display_dir) ||
        snprintf(p.levels, sizeof(p.levels), "%s/levels", display_dir) >= (int)sizeof(p.levels) ||
        snprintf(p.saved_levels, sizeof(p.saved_levels), "%s/config/system/rgds-brightness", root) >= (int)sizeof(p.saved_levels) ||
        snprintf(p.state, sizeof(p.state), "%s/control-panel.status", run) >= (int)sizeof(p.state) ||
        snprintf(off, sizeof(off), "%s/display/lower-off", run) >= (int)sizeof(off))
        return 2;
    FT_Library library;
    if (FT_Init_FreeType(&library) || FT_New_Face(library, font_path, 0, &p.font))
        return 1;
    p.button = find_input("adc-keys");
    p.touch = find_input("gt9xx-0");
    if (p.button < 0 || p.touch < 0 ||
        ioctl(p.touch, EVIOCGABS(ABS_X), &p.range_x) ||
        ioctl(p.touch, EVIOCGABS(ABS_Y), &p.range_y) ||
        p.range_x.minimum >= p.range_x.maximum || p.range_y.minimum >= p.range_y.maximum)
        return 1;
    struct input_absinfo slot;
    if (ioctl(p.touch, EVIOCGABS(ABS_MT_SLOT), &slot) == 0 &&
        slot.minimum == 0 && slot.maximum >= 0 && slot.maximum < TOUCH_SLOTS &&
        ioctl(p.touch, EVIOCGABS(ABS_MT_POSITION_X), &p.mt_x) == 0 &&
        ioctl(p.touch, EVIOCGABS(ABS_MT_POSITION_Y), &p.mt_y) == 0 &&
        p.mt_x.minimum < p.mt_x.maximum && p.mt_y.minimum < p.mt_y.maximum) {
        p.mt_count = slot.maximum + 1;
        p.mt_slot = slot.value;
    }
    if (access(clients, R_OK))
        mount("debugfs", "/sys/kernel/debug", "debugfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0700");
    p.blanked = access(off, F_OK) == 0;
    read_levels(&p);
    grab_touch(&p, p.blanked);

    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGINT);
    sigprocmask(SIG_BLOCK, &signals, NULL);
    int sigfd = signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK);
    if (sigfd < 0)
        return 1;
    update_state(&p);
    int levels_fd = watch_levels(display_dir);
    struct pollfd fds[] = {
        { p.button, POLLIN, 0 }, { p.touch, 0, 0 }, { sigfd, POLLIN, 0 },
        { levels_fd, POLLIN, 0 },
    };
    long long down_at = 0, next_sample = 0, next_paint = 0;
    bool long_sent = false, stop = false;
    while (!stop) {
        long long until = now_ms();
        int timeout = -1;
        if (p.requested)
            timeout = next_paint > until ? (int)(next_paint - until) : 0;
        if (down_at && !long_sent) {
            int hold = down_at + HOLD_MS > until ? (int)(down_at + HOLD_MS - until) : 0;
            if (timeout < 0 || hold < timeout)
                timeout = hold;
        }
        fds[1].events = p.touch_grabbed && p.requested ? POLLIN : 0;
        if (poll(fds, sizeof(fds) / sizeof(fds[0]), timeout) < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL))
            break;
        struct signalfd_siginfo sig;
        if (fds[2].revents & POLLIN && read(sigfd, &sig, sizeof(sig)) == sizeof(sig))
            stop = true;
        if (stop)
            break;
        struct input_event ev;
        if (fds[0].revents & POLLIN) {
            while (read(p.button, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_SYN && ev.code == SYN_DROPPED)
                    down_at = 0;
                if (ev.type != EV_KEY || ev.code != KEY_BACK)
                    continue;
                if (ev.value == 1) {
                    down_at = now_ms();
                    long_sent = false;
                } else if (ev.value == 0 && down_at) {
                    if (!long_sent) {
                        control(&p, now_ms() - down_at >= HOLD_MS);
                        next_paint = next_sample = 0;
                    }
                    down_at = 0;
                }
            }
        }
        until = now_ms();
        if (down_at && !long_sent && until - down_at >= HOLD_MS) {
            long_sent = true;
            control(&p, true);
            next_paint = next_sample = 0;
        }
        if ((fds[1].revents & POLLIN) && read_touch(&p))
            next_paint = 0;
        if ((fds[3].revents & POLLIN) && levels_replaced(levels_fd) &&
            p.requested && read_levels(&p))
            next_paint = 0;
        if (p.requested && until >= next_paint) {
            if (until >= next_sample) {
                sample_usage(&p);
                next_sample = until + UPDATE_MS;
            }
            read_levels(&p);
            bool drawn = show(&p);
            grab_touch(&p, drawn);
            next_paint = drawn ? next_sample : until + 250;
            update_state(&p);
        }
    }
    release_overlay(&p.layer);
    grab_touch(&p, false);
    if (levels_fd >= 0)
        close(levels_fd);
    close(sigfd);
    close(p.button);
    close(p.touch);
    FT_Done_Face(p.font);
    FT_Done_FreeType(library);
    unlink(p.state);
    return 0;
}
