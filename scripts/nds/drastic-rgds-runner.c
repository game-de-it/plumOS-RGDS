// Display the ARMHF NDS driver's shared frames on the two RGDS DSI outputs.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

enum { WIDTH = 640, HEIGHT = 480 };
enum { TEXTURE_TOP, TEXTURE_TOUCH, TEXTURE_MENU = 5 };
enum { SHM_FLUSH, SHM_FLIP, SHM_QUIT };

// Steward NDS GKD_MINIPLUS shared-memory ABI, also used by the ARMHF producer.
struct rect { int32_t x, y, width, height; };
struct frame_slot {
    uint32_t valid;
    uint8_t command, texture, layout, filter;
    uint32_t pitch, alpha, length;
    struct rect source, destination;
    uint8_t pixels[WIDTH * HEIGHT * 4];
};
_Static_assert(__builtin_offsetof(struct frame_slot, pixels) == 52, "NDS frame ABI");

static const char *const properties[] = {
    "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H",
    "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H",
};
struct buffer {
    struct drm_mode_create_dumb memory;
    uint32_t fb;
    uint8_t *pixels;
    uint32_t width, height;
};
struct panel {
    drmModeModeInfo mode;
    drmModeCrtc *previous;
    uint32_t connector, crtc, plane;
    uint32_t property[sizeof(properties) / sizeof(properties[0])];
    struct buffer buffers[2];
    unsigned front;
    bool changed, modeset;
};

static volatile sig_atomic_t stopping;

static void stop(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static bool create_buffer(int fd, struct buffer *buffer)
{
    buffer->memory = (struct drm_mode_create_dumb){.width = WIDTH, .height = HEIGHT, .bpp = 32};
    struct drm_mode_map_dumb map = {0};
    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &buffer->memory) ||
        drmModeAddFB(fd, WIDTH, HEIGHT, 24, 32, buffer->memory.pitch, buffer->memory.handle, &buffer->fb))
        return false;
    map.handle = buffer->memory.handle;
    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map))
        return false;
    void *pixels = mmap(NULL, buffer->memory.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
    if (pixels == MAP_FAILED)
        return false;
    buffer->pixels = pixels;
    buffer->width = WIDTH;
    buffer->height = HEIGHT;
    return true;
}

static void destroy_panel(int fd, struct panel *panel)
{
    if (panel->modeset && panel->previous && panel->previous->mode_valid)
        drmModeSetCrtc(fd, panel->crtc, panel->previous->buffer_id,
                       panel->previous->x, panel->previous->y, &panel->connector, 1, &panel->previous->mode);
    if (panel->previous)
        drmModeFreeCrtc(panel->previous);
    for (size_t i = 0; i < 2; ++i) {
        struct buffer *buffer = &panel->buffers[i];
        if (buffer->pixels)
            munmap(buffer->pixels, buffer->memory.size);
        if (buffer->fb)
            drmModeRmFB(fd, buffer->fb);
        if (buffer->memory.handle) {
            struct drm_mode_destroy_dumb destroy = {.handle = buffer->memory.handle};
            drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        }
    }
}

static bool plane_properties(int fd, struct panel *panel, uint32_t plane_id)
{
    drmModeObjectProperties *values = drmModeObjectGetProperties(fd, plane_id, DRM_MODE_OBJECT_PLANE);
    if (!values)
        return false;
    bool primary = false;
    memset(panel->property, 0, sizeof(panel->property));
    for (uint32_t i = 0; i < values->count_props; ++i) {
        drmModePropertyRes *prop = drmModeGetProperty(fd, values->props[i]);
        if (!prop)
            continue;
        if (!strcmp(prop->name, "type"))
            primary = values->prop_values[i] == DRM_PLANE_TYPE_PRIMARY;
        for (size_t p = 0; p < sizeof(properties) / sizeof(properties[0]); ++p)
            if (!strcmp(prop->name, properties[p]))
                panel->property[p] = prop->prop_id;
        drmModeFreeProperty(prop);
    }
    drmModeFreeObjectProperties(values);
    for (size_t p = 0; p < sizeof(properties) / sizeof(properties[0]); ++p)
        if (!panel->property[p])
            return false;
    return primary;
}

static bool find_panel(int fd, struct panel *panel, unsigned dsi)
{
    drmModeRes *resources = drmModeGetResources(fd);
    if (!resources)
        return false;
    uint32_t possible = 0;
    for (int i = 0; i < resources->count_connectors; ++i) {
        drmModeConnector *connector = drmModeGetConnector(fd, resources->connectors[i]);
        if (!connector)
            continue;
        if (connector->connector_type == DRM_MODE_CONNECTOR_DSI && connector->connector_type_id == dsi &&
            connector->connection == DRM_MODE_CONNECTED && connector->count_modes) {
            panel->connector = connector->connector_id;
            panel->mode = connector->modes[0];
            for (int j = 0; j < connector->count_encoders; ++j) {
                drmModeEncoder *encoder = drmModeGetEncoder(fd, connector->encoders[j]);
                if (!encoder)
                    continue;
                possible |= encoder->possible_crtcs;
                if (encoder->encoder_id == connector->encoder_id)
                    panel->crtc = encoder->crtc_id;
                drmModeFreeEncoder(encoder);
            }
        }
        drmModeFreeConnector(connector);
    }
    // The RGDS routes DSI-1 to the second video port and DSI-2 to the first.
    unsigned index = dsi == 1 ? 1 : 0;
    if (!panel->crtc && index < (unsigned)resources->count_crtcs && (possible & (1u << index)))
        panel->crtc = resources->crtcs[index];
    for (int i = 0; i < resources->count_crtcs; ++i)
        if (panel->crtc == resources->crtcs[i])
            index = i;
    drmModeFreeResources(resources);
    if (!panel->crtc)
        return false;

    drmModePlaneRes *planes = drmModeGetPlaneResources(fd);
    if (!planes)
        return false;
    for (uint32_t i = 0; i < planes->count_planes; ++i) {
        drmModePlane *candidate = drmModeGetPlane(fd, planes->planes[i]);
        if (!candidate)
            continue;
        if ((candidate->possible_crtcs & (1u << index)) &&
            (!candidate->crtc_id || candidate->crtc_id == panel->crtc) &&
            plane_properties(fd, panel, candidate->plane_id))
            panel->plane = candidate->plane_id;
        drmModeFreePlane(candidate);
        if (panel->plane)
            break;
    }
    drmModeFreePlaneResources(planes);
    return panel->plane != 0;
}

static bool start_panel(int fd, struct panel *panel, unsigned dsi)
{
    if (!find_panel(fd, panel, dsi) ||
        !create_buffer(fd, &panel->buffers[0]) || !create_buffer(fd, &panel->buffers[1]))
        return false;
    panel->previous = drmModeGetCrtc(fd, panel->crtc);
    panel->modeset = !drmModeSetCrtc(fd, panel->crtc, panel->buffers[0].fb,
                                     0, 0, &panel->connector, 1, &panel->mode);
    return panel->modeset;
}

static bool copy_image(struct buffer *buffer, const struct frame_slot *slot)
{
    int width = slot->source.width, height = slot->source.height;
    if (width <= 0 || width > WIDTH || height <= 0 || height > HEIGHT ||
        slot->pitch < (unsigned)width * 4 || slot->pitch > sizeof(slot->pixels) / (unsigned)height ||
        slot->length < slot->pitch * (unsigned)height)
        return false;
    for (int y = 0; y < height; ++y)
        memcpy(buffer->pixels + y * buffer->memory.pitch, slot->pixels + y * slot->pitch, width * 4);
    buffer->width = width;
    buffer->height = height;
    return true;
}

static bool present(int fd, struct panel panels[2])
{
    if (!panels[0].changed && !panels[1].changed)
        return true;
    drmModeAtomicReq *request = drmModeAtomicAlloc();
    if (!request)
        return false;
    bool ok = true;
    for (size_t i = 0; i < 2; ++i) {
        struct panel *panel = &panels[i];
        if (!panel->changed)
            continue;
        struct buffer *buffer = &panel->buffers[1 - panel->front];
        const uint64_t values[] = {
            buffer->fb, panel->crtc, 0, 0, buffer->width << 16, buffer->height << 16,
            0, 0, panel->mode.hdisplay, panel->mode.vdisplay,
        };
        for (size_t p = 0; p < sizeof(values) / sizeof(values[0]); ++p)
            if (drmModeAtomicAddProperty(request, panel->plane, panel->property[p], values[p]) < 0)
                ok = false;
    }
    ok = ok && drmModeAtomicCommit(fd, request, 0, NULL) == 0;
    drmModeAtomicFree(request);
    for (size_t i = 0; i < 2; ++i) {
        if (panels[i].changed && ok)
            panels[i].front = 1 - panels[i].front;
        panels[i].changed = false;
    }
    return ok;
}

static void acknowledge(struct frame_slot *slot)
{
    __atomic_store_n(&slot->valid, 0, __ATOMIC_RELEASE);
    syscall(SYS_futex, &slot->valid, FUTEX_WAKE, 2, NULL, NULL, 0);
}

int main(void)
{
    const char *device = getenv("PLUMOS_DRM_DEVICE");
    int fd = open(device && *device ? device : "/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return 1;
    struct panel panels[2] = {0};
    struct frame_slot *slot = MAP_FAILED;
    struct frame_slot *menu = NULL;
    int shared = -1, result = 1;
    const char *name = "/NDS_SHM";
    const struct sigaction action = {.sa_handler = stop};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);

    if (drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1) ||
        !start_panel(fd, &panels[0], 1) || !start_panel(fd, &panels[1], 2)) {
        perror("DraStic RGDS dual display");
        goto done;
    }
    menu = malloc(sizeof(*menu));
    shared = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (!menu || shared < 0 || ftruncate(shared, sizeof(*slot)))
        goto done;
    slot = mmap(NULL, sizeof(*slot), PROT_READ | PROT_WRITE, MAP_SHARED, shared, 0);
    if (slot == MAP_FAILED)
        goto done;

    fprintf(stderr, "DraStic RGDS: DSI-1 crtc=%u plane=%u, DSI-2 crtc=%u plane=%u\n",
            panels[0].crtc, panels[0].plane, panels[1].crtc, panels[1].plane);
    bool menu_dirty = false, game = false;
    result = 0;
    while (!stopping) {
        if (!__atomic_load_n(&slot->valid, __ATOMIC_ACQUIRE)) {
            const struct timespec timeout = {0, 100000000};
            syscall(SYS_futex, &slot->valid, FUTEX_WAIT, 0, &timeout, NULL, 0);
            continue;
        }
        uint8_t command = slot->command;
        if (command == SHM_FLUSH) {
            if (slot->texture <= TEXTURE_TOUCH) {
                struct panel *panel = &panels[slot->texture];
                panel->changed |= copy_image(&panel->buffers[1 - panel->front], slot);
                game = true;
            } else if (slot->texture == TEXTURE_MENU && slot->length <= sizeof(menu->pixels)) {
                memcpy(menu, slot, __builtin_offsetof(struct frame_slot, pixels) + slot->length);
                menu_dirty = true;
            }
        }
        acknowledge(slot);
        if (command == SHM_QUIT)
            break;
        if (command == SHM_FLIP) {
            if (menu_dirty && !game)
                panels[0].changed |= copy_image(&panels[0].buffers[1 - panels[0].front], menu);
            menu_dirty = game = false;
            if (!present(fd, panels)) {
                perror("DraStic RGDS frame");
                result = 1;
                break;
            }
        }
    }

done:
    if (slot != MAP_FAILED)
        munmap(slot, sizeof(*slot));
    if (shared >= 0) {
        close(shared);
        shm_unlink(name);
    }
    free(menu);
    destroy_panel(fd, &panels[1]);
    destroy_panel(fd, &panels[0]);
    close(fd);
    return result;
}
