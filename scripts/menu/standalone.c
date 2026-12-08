#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include "../3ds/rgds-controls.h"

enum azahar_row {
    RESUME, SAVE_STATE, LOAD_STATE, FPS_DISPLAY, INTEGER_SCALING, LOW_QUALITY, EXIT_GAME,
};

struct menu {
    drmModeCrtc *game;
    int fd;
    uint32_t connector, fb;
    struct drm_mode_create_dumb buffer;
    void *pixels;
    int selected;
    unsigned slot;
    bool azahar_options, integer_scaling, low_quality, quality_restart;
};

static volatile sig_atomic_t stopping;

static void stop(int signal_number)
{
    stopping = signal_number;
}

static int virtual_keyboard(void)
{
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0)
        goto fail;
    /* Advertise a keyboard so SDL's udev backend attaches it before use. */
    for (int key = KEY_ESC; key <= KEY_CAPSLOCK; ++key)
        if (ioctl(fd, UI_SET_KEYBIT, key) < 0)
            goto fail;
    struct uinput_setup setup = {
        .id = {.bustype = BUS_VIRTUAL, .vendor = 1, .product = 1},
        .name = "plumOS RGDS Menu Keyboard",
    };
    if (ioctl(fd, UI_DEV_SETUP, &setup) == 0 && ioctl(fd, UI_DEV_CREATE) == 0)
        return fd;
fail:
    close(fd);
    return -1;
}

static void forward_menu_key(int fd, const struct input_event *event)
{
    struct input_event keys[] = {
        {.type = EV_KEY, .code = KEY_ESC, .value = event->value},
        {.type = EV_SYN, .code = SYN_REPORT},
    };
    if (write(fd, keys, sizeof(keys)) != (ssize_t)sizeof(keys))
        perror("RGDS virtual menu key");
}

static int game_display(pid_t pid)
{
    const char *card = getenv("PLUMOS_DRM_DEVICE");
    if (!card || !*card)
        card = "/dev/dri/card0";
    char directory[40], path[64], link[128];
    snprintf(directory, sizeof(directory), "/proc/%ld/fd", (long)pid);
    DIR *fds = opendir(directory);
    if (!fds)
        return -1;
    int process_fd = syscall(SYS_pidfd_open, pid, 0);
    int display = -1;
    struct dirent *entry;
    while (process_fd >= 0 && (entry = readdir(fds))) {
        char *end;
        long number = strtol(entry->d_name, &end, 10);
        if (*end || number < 0 || number > INT32_MAX)
            continue;
        snprintf(path, sizeof(path), "%s/%ld", directory, number);
        ssize_t length = readlink(path, link, sizeof(link) - 1);
        if (length < 0)
            continue;
        link[length] = '\0';
        if (strcmp(link, card))
            continue;
        int fd = syscall(SYS_pidfd_getfd, process_fd, (int)number, 0);
        if (fd >= 0) {
            if (drmIsMaster(fd)) {
                display = fd;
                break;
            }
            close(fd);
        }
    }
    if (process_fd >= 0)
        close(process_fd);
    closedir(fds);
    return display;
}

static bool upper_display(struct menu *menu)
{
    drmModeRes *resources = drmModeGetResources(menu->fd);
    if (!resources)
        return false;
    for (int i = 0; i < resources->count_connectors && !menu->game; ++i) {
        drmModeConnector *connector = drmModeGetConnectorCurrent(menu->fd, resources->connectors[i]);
        if (!connector)
            continue;
        if (connector->connector_type == DRM_MODE_CONNECTOR_DSI && connector->connector_type_id == 1 &&
            connector->connection == DRM_MODE_CONNECTED && connector->encoder_id) {
            drmModeEncoder *encoder = drmModeGetEncoder(menu->fd, connector->encoder_id);
            if (encoder) {
                menu->connector = connector->connector_id;
                menu->game = drmModeGetCrtc(menu->fd, encoder->crtc_id);
                drmModeFreeEncoder(encoder);
            }
        }
        drmModeFreeConnector(connector);
    }
    drmModeFreeResources(resources);
    return menu->game && menu->game->mode_valid && menu->game->buffer_id;
}

static void fill(struct menu *menu, int x, int y, int width, int height, uint32_t color)
{
    for (int row = y; row < y + height; ++row) {
        uint32_t *line = (uint32_t *)((char *)menu->pixels + row * menu->buffer.pitch);
        for (int col = x; col < x + width; ++col)
            line[col] = color;
    }
}

static void text(struct menu *menu, FT_Face font, const char *label, int x, int y)
{
    for (; *label; ++label) {
        if (FT_Load_Char(font, (unsigned char)*label, FT_LOAD_RENDER))
            continue;
        FT_GlyphSlot glyph = font->glyph;
        for (unsigned int row = 0; row < glyph->bitmap.rows; ++row) {
            int dy = y - glyph->bitmap_top + row;
            if (dy < 0 || dy >= (int)menu->buffer.height)
                continue;
            uint32_t *line = (uint32_t *)((char *)menu->pixels + dy * menu->buffer.pitch);
            for (unsigned int col = 0; col < glyph->bitmap.width; ++col) {
                int dx = x + glyph->bitmap_left + col;
                if (dx >= 0 && dx < (int)menu->buffer.width &&
                    glyph->bitmap.buffer[row * glyph->bitmap.pitch + col] > 95)
                    line[dx] = 0xeff3f8;
            }
        }
        x += glyph->advance.x >> 6;
    }
}

static bool paint(struct menu *menu, const char *engine)
{
    FT_Library library;
    FT_Face font;
    const char *root = getenv("PLUMOS_ROOT");
    char path[4096];
    if (!root || snprintf(path, sizeof(path), "%s/fonts/default.otf", root) >= (int)sizeof(path))
        return false;
    if (FT_Init_FreeType(&library))
        return false;
    if (FT_New_Face(library, path, 0, &font)) {
        FT_Done_FreeType(library);
        return false;
    }

    const int width = menu->buffer.width, height = menu->buffer.height;
    const int x = width / 8, y = height / (menu->azahar_options ? 7 : 5);
    const int row = height / (menu->azahar_options ? 11 : 9);
    fill(menu, 0, 0, width, height, 0x101a26);
    FT_Set_Pixel_Sizes(font, 0, height / 15);
    text(menu, font, engine, x, y);
    FT_Set_Pixel_Sizes(font, 0, height / 21);
    fill(menu, x - 12, y + (menu->selected + 1) * row - row / 2,
         width - 2 * x + 24, row, 0x285873);
    text(menu, font, "Resume", x, y + row + row / 7);
    if (menu->azahar_options) {
        char label[40];
        snprintf(label, sizeof(label), "Save state (slot %02u)", menu->slot);
        text(menu, font, label, x, y + 2 * row + row / 7);
        snprintf(label, sizeof(label), "Load state (slot %02u)", menu->slot);
        text(menu, font, label, x, y + 3 * row + row / 7);
        text(menu, font, "Toggle game FPS display", x, y + 4 * row + row / 7);
        text(menu, font, menu->integer_scaling ? "Integer scaling: On" : "Integer scaling: Off",
             x, y + 5 * row + row / 7);
        const char *quality = menu->low_quality ? "Low quality: On" : "Low quality: Off";
        if (menu->quality_restart && menu->low_quality)
            quality = "Low quality: On after restart";
        text(menu, font, quality, x, y + 6 * row + row / 7);
    }
    text(menu, font, "Exit", x, y + (menu->azahar_options ? EXIT_GAME + 1 : 2) * row + row / 7);
    FT_Set_Pixel_Sizes(font, 0, height / 27);
    text(menu, font, menu->azahar_options ? "A Select    B / RG Resume    Left / Right Slot"
                                        : "A  Select       B / RG  Resume", x,
         menu->azahar_options ? height - height / 12 : height - y);
    FT_Done_Face(font);
    FT_Done_FreeType(library);
    return true;
}

static bool switch_framebuffer(struct menu *menu, uint32_t fb)
{
    return drmModeSetCrtc(menu->fd, menu->game->crtc_id, fb,
                          0, 0, &menu->connector, 1, &menu->game->mode) == 0;
}

static bool show_menu(struct menu *menu, pid_t pid, const char *engine)
{
    menu->fd = game_display(pid);
    if (menu->fd < 0 || !upper_display(menu))
        return false;

    menu->buffer = (struct drm_mode_create_dumb){
        .width = menu->game->mode.hdisplay, .height = menu->game->mode.vdisplay, .bpp = 32,
    };
    struct drm_mode_map_dumb map = {0};
    if (drmIoctl(menu->fd, DRM_IOCTL_MODE_CREATE_DUMB, &menu->buffer) < 0 ||
        drmModeAddFB(menu->fd, menu->buffer.width, menu->buffer.height, 24, 32,
                     menu->buffer.pitch, menu->buffer.handle, &menu->fb) < 0)
        return false;
    map.handle = menu->buffer.handle;
    if (drmIoctl(menu->fd, DRM_IOCTL_MODE_MAP_DUMB, &map) < 0)
        return false;
    menu->pixels = mmap(NULL, menu->buffer.size, PROT_READ | PROT_WRITE, MAP_SHARED, menu->fd, map.offset);
    return menu->pixels != MAP_FAILED && paint(menu, engine) && switch_framebuffer(menu, menu->fb);
}

static void release_menu(struct menu *menu, bool restore)
{
    if (restore && !switch_framebuffer(menu, menu->game->buffer_id))
        perror("RGDS restore game display");
    if (menu->pixels && menu->pixels != MAP_FAILED)
        munmap(menu->pixels, menu->buffer.size);
    if (menu->fb)
        drmModeRmFB(menu->fd, menu->fb);
    if (menu->buffer.handle) {
        struct drm_mode_destroy_dumb destroy = {.handle = menu->buffer.handle};
        drmIoctl(menu->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
    }
    if (menu->game)
        drmModeFreeCrtc(menu->game);
    if (menu->fd >= 0)
        close(menu->fd);
    *menu = (struct menu){.fd = -1};
}

static void terminate_game(pid_t game, int signal_number)
{
    int status;
    kill(game, SIGCONT);
    kill(game, signal_number);
    /* Some SDL game engines handle termination only in their main event loop. */
    for (int retry = 0; retry < 30; ++retry) {
        pid_t result = waitpid(game, &status, WNOHANG);
        if (result == game || (result < 0 && errno != EINTR))
            return;
        usleep(100000);
    }
    kill(game, SIGKILL);
    while (waitpid(game, &status, 0) < 0 && errno == EINTR) {}
}

static void move_selection(struct menu *menu, int direction)
{
    const int last = menu->azahar_options ? EXIT_GAME : 1;
    int next = menu->selected + direction;
    if (next >= 0 && next <= last)
        menu->selected = next;
}

static void change_slot(struct menu *menu, unsigned *slot, bool right)
{
    if (!menu->azahar_options || (menu->selected != SAVE_STATE && menu->selected != LOAD_STATE))
        return;
    const unsigned offset = right ? 1 : RGDS_AZAHAR_SLOT_COUNT - 1;
    *slot = (*slot - 1 + offset) % RGDS_AZAHAR_SLOT_COUNT + 1;
    menu->slot = *slot;
}

static bool send_azahar_command(int fd, enum rgds_azahar_command command)
{
    const uint8_t byte = command;
    if (send(fd, &byte, 1, MSG_NOSIGNAL) == 1)
        return true;
    perror("RGDS Azahar menu command");
    return false;
}

static bool save_quality_for_restart(bool enabled)
{
    const char *path = getenv(RGDS_AZAHAR_STATES_DIR);
    const int directory = path ? open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
    if (directory < 0)
        return false;
    bool saved;
    if (enabled) {
        const int marker = openat(directory, RGDS_AZAHAR_LOW_QUALITY_MARKER,
                                  O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
        saved = marker >= 0 && close(marker) == 0;
    } else {
        saved = unlinkat(directory, RGDS_AZAHAR_LOW_QUALITY_MARKER, 0) == 0 || errno == ENOENT;
    }
    close(directory);
    return saved;
}

int main(int argc, char **argv)
{
    const bool key_mode = argc >= 2 && !strcmp(argv[1], "key");
    const bool azahar_mode = argc >= 2 && !strcmp(argv[1], "pause-azahar");
    const bool pause_mode = azahar_mode || (argc >= 2 && !strcmp(argv[1], "pause"));
    int command = key_mode ? 2 : 3;
    if ((!key_mode && !pause_mode) || argc <= command)
        return 2;

    const char *pad = getenv("PLUMOS_INPUT_EVENT");
    int input = pad ? open(pad, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
    int keyboard = key_mode && input >= 0 ? virtual_keyboard() : -1;
    if (input < 0 || (key_mode && keyboard < 0)) {
        perror("RGDS menu input");
        execvp(argv[command], &argv[command]);
        return 127;
    }

    struct sigaction action = {.sa_handler = stop};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    int controls[2] = {-1, -1};
    if (azahar_mode && socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK,
                                 0, controls) < 0)
        perror("RGDS Azahar menu socket");
    pid_t parent = getpid(), game = fork();
    if (game < 0)
        return 1;
    if (!game) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0 || getppid() != parent)
            _exit(127);
        if (controls[1] >= 0) {
            char descriptor[16];
            close(controls[0]);
            snprintf(descriptor, sizeof(descriptor), "%d", controls[1]);
            if (fcntl(controls[1], F_SETFD, 0) < 0 ||
                setenv(RGDS_AZAHAR_CONTROL_FD, descriptor, 1) < 0)
                _exit(127);
        }
        execvp(argv[command], &argv[command]);
        _exit(127);
    }
    if (controls[1] >= 0)
        close(controls[1]);

    struct menu menu = {.fd = -1};
    bool opened = false, pressed = false, quit = false;
    const char *initial_integer = getenv(RGDS_AZAHAR_INTEGER_SCALING);
    bool integer_scaling = initial_integer && !strcmp(initial_integer, "1");
    const char *initial_quality = getenv(RGDS_AZAHAR_LOW_QUALITY);
    bool low_quality = initial_quality && !strcmp(initial_quality, "1");
    const char *restart_quality = getenv(RGDS_AZAHAR_QUALITY_RESTART);
    const bool quality_restart = restart_quality && !strcmp(restart_quality, "1");
    unsigned slot = 1;
    struct pollfd poll_input = {.fd = input, .events = POLLIN};
    int status = 0;
    pid_t finished = 0;
    while (!stopping && (finished = waitpid(game, &status, WNOHANG)) == 0) {
        if (poll(&poll_input, 1, 200) <= 0)
            continue;
        if (!(poll_input.revents & POLLIN)) {
            poll_input.fd = -1;
            if (opened) {
                release_menu(&menu, true);
                kill(game, SIGCONT);
                opened = false;
            }
            continue;
        }
        struct input_event event;
        while (read(input, &event, sizeof(event)) == sizeof(event)) {
            if (event.type == EV_SYN && event.code == SYN_DROPPED) {
                pressed = false;
                continue;
            }
            if (opened && event.type == EV_ABS && event.code == ABS_HAT0Y && event.value) {
                move_selection(&menu, event.value > 0 ? 1 : -1);
                (void)paint(&menu, argv[2]);
            }
            if (opened && event.type == EV_ABS && event.code == ABS_HAT0X && event.value) {
                change_slot(&menu, &slot, event.value > 0);
                (void)paint(&menu, argv[2]);
            }
            if (event.type != EV_KEY || event.value == 2)
                continue;
            if (key_mode) {
                if (event.code == BTN_TL2)
                    forward_menu_key(keyboard, &event);
                continue;
            }
            if (event.code == BTN_TL2 && event.value) {
                pressed = true;
                continue;
            }
            if (!opened) {
                if (event.code != BTN_TL2 || !pressed)
                    continue;
                pressed = false;
                if (ioctl(input, EVIOCGRAB, 1) < 0)
                    continue;
                if (kill(game, SIGSTOP) == 0) {
                    int paused;
                    pid_t changed = waitpid(game, &paused, WUNTRACED);
                    if (changed == game && WIFSTOPPED(paused)) {
                        menu.azahar_options = controls[0] >= 0;
                        menu.integer_scaling = integer_scaling;
                        menu.low_quality = low_quality;
                        menu.quality_restart = quality_restart;
                        menu.slot = slot;
                        opened = show_menu(&menu, game, argv[2]);
                    } else if (changed == game) {
                        return WIFEXITED(paused) ? WEXITSTATUS(paused) : 128 + WTERMSIG(paused);
                    }
                }
                if (!opened) {
                    fprintf(stderr, "RGDS game menu: display is not available\n");
                    release_menu(&menu, false);
                    ioctl(input, EVIOCGRAB, 0);
                    kill(game, SIGCONT);
                }
            } else if (!event.value) {
                if (event.code == BTN_DPAD_UP || event.code == BTN_DPAD_DOWN) {
                    move_selection(&menu, event.code == BTN_DPAD_DOWN ? 1 : -1);
                    (void)paint(&menu, argv[2]);
                } else if (event.code == BTN_DPAD_LEFT || event.code == BTN_DPAD_RIGHT) {
                    change_slot(&menu, &slot, event.code == BTN_DPAD_RIGHT);
                    (void)paint(&menu, argv[2]);
                } else if ((event.code == BTN_TL2 && pressed) || event.code == BTN_EAST || event.code == BTN_SOUTH) {
                    if (event.code == BTN_SOUTH && menu.azahar_options) {
                        if (menu.selected == LOW_QUALITY) {
                            const bool changed = quality_restart
                                ? save_quality_for_restart(!low_quality)
                                : send_azahar_command(controls[0], low_quality ? RGDS_LOW_QUALITY_OFF
                                                                               : RGDS_LOW_QUALITY_ON);
                            if (changed) {
                                menu.low_quality = low_quality = !low_quality;
                                (void)paint(&menu, argv[2]);
                            }
                            continue;
                        }
                        if (menu.selected == INTEGER_SCALING) {
                            if (send_azahar_command(controls[0], integer_scaling ? RGDS_INTEGER_SCALING_OFF
                                                                               : RGDS_INTEGER_SCALING_ON)) {
                                menu.integer_scaling = integer_scaling = !integer_scaling;
                                (void)paint(&menu, argv[2]);
                            }
                            continue;
                        }
                        if (menu.selected == SAVE_STATE || menu.selected == LOAD_STATE) {
                            const unsigned first = menu.selected == SAVE_STATE ? RGDS_SAVE_SLOT_FIRST
                                                                              : RGDS_LOAD_SLOT_FIRST;
                            if (!send_azahar_command(controls[0], first + slot - 1))
                                continue;
                        }
                        if (menu.selected == FPS_DISPLAY && !send_azahar_command(controls[0], RGDS_TOGGLE_FPS_OVERLAY))
                            continue;
                    }
                    quit = event.code == BTN_SOUTH && menu.selected == (menu.azahar_options ? EXIT_GAME : 1);
                    pressed = false;
                    release_menu(&menu, true);
                    ioctl(input, EVIOCGRAB, 0);
                    kill(game, SIGCONT);
                    opened = false;
                    if (quit) {
                        stopping = SIGTERM;
                        break;
                    }
                }
            }
        }
    }
    if (opened)
        release_menu(&menu, true);
    close(input);
    if (controls[0] >= 0)
        close(controls[0]);
    if (keyboard >= 0)
        close(keyboard);
    if (stopping) {
        if (!finished)
            terminate_game(game, stopping);
        return quit ? 0 : 128 + stopping;
    }
    if (finished < 0)
        return 1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
