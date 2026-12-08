#define _GNU_SOURCE
#include <dlfcn.h>
#include <linux/input.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

/* Translate the RGDS pad into the evdev codes the ARMHF NDS driver reads. */
ssize_t read(int fd, void *buffer, size_t length)
{
    static ssize_t (*libc_read)(int, void *, size_t);
    static int horizontal, vertical;
    static struct input_event pending;
    static int pending_fd = -1;
    if (!libc_read)
        libc_read = dlsym(RTLD_NEXT, "read");
    struct input_event *event = buffer;
    if (fd == pending_fd && length == sizeof(*event)) {
        *event = pending;
        pending_fd = -1;
        return sizeof(*event);
    }
    ssize_t count = libc_read(fd, buffer, length);
    if (count != sizeof(*event) ||
        (event->type != EV_KEY && (event->type != EV_ABS ||
         (event->code != ABS_HAT0X && event->code != ABS_HAT0Y))))
        return count;

    const char *pad = getenv("PLUMOS_DRASTIC_INPUT");
    struct stat source, device;
    if (!pad || stat(pad, &source) || fstat(fd, &device) ||
        !S_ISCHR(device.st_mode) || device.st_rdev != source.st_rdev)
        return count;

    if (event->type == EV_ABS) {
        int *current = event->code == ABS_HAT0X ? &horizontal : &vertical;
        int negative = event->code == ABS_HAT0X ? BTN_DPAD_LEFT : BTN_DPAD_UP;
        int positive = event->code == ABS_HAT0X ? BTN_DPAD_RIGHT : BTN_DPAD_DOWN;
        int next = event->value < 0 ? negative : event->value > 0 ? positive : 0;
        if (*current == next)
            return count;
        event->type = EV_KEY;
        event->code = *current ? *current : next;
        event->value = !*current;
        if (*current && next) {
            pending = *event;
            pending.code = next;
            pending.value = 1;
            pending_fd = fd;
        }
        *current = next;
        return count;
    }

    switch (event->code) {
    case BTN_SOUTH: event->code = BTN_EAST; break;
    case BTN_EAST: event->code = BTN_SOUTH; break;
    case BTN_C: event->code = BTN_NORTH; break;
    case BTN_WEST: event->code = BTN_TL; break;
    case BTN_Z: event->code = BTN_TR; break;
    case BTN_TL: event->code = BTN_SELECT; break;
    case BTN_TR: event->code = BTN_START; break;
    case BTN_TL2: event->code = BTN_MODE; break;
    case BTN_SELECT: event->code = BTN_TL2; break;
    case BTN_START: event->code = BTN_TR2; break;
    }
    return count;
}
