// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include "rgds-controls.h"

enum field { FB, CRTC, SX, SY, SW, SH, DX, DY, DW, DH, FENCE, N_FIELDS };
static const char *const property_names[N_FIELDS] = {
    "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H",
    "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H", "IN_FENCE_FD"
};
struct plane {
    uint32_t id, crtc, pipe, prop[N_FIELDS];
};
struct item {
    uint32_t object, property;
    uint64_t value;
};

static int (*next_add)(drmModeAtomicReqPtr, uint32_t, uint32_t, uint64_t);
static int (*next_commit)(int, drmModeAtomicReqPtr, uint32_t, void *);
static int (*next_event)(int, drmEventContextPtr);
static struct plane upper, lower;
static atomic_int display_fd = -1;
static atomic_uint timing_crtc;
static int failed_fd = -1;
static atomic_bool menu_active;
static atomic_bool half_rate;
static atomic_uint_fast64_t paced_target;
static atomic_uint expected_flips, seen_flips;
static bool lower_enabled;
static bool announced;
static _Thread_local struct {
    drmModeAtomicReqPtr request;
    struct item items[48];
    size_t count;
    bool overflow;
} pending;
static _Thread_local drmEventContextPtr event_handler;

__attribute__((constructor))
static void initialize(void)
{
    next_add = dlsym(RTLD_NEXT, "drmModeAtomicAddProperty");
    next_commit = dlsym(RTLD_NEXT, "drmModeAtomicCommit");
    next_event = dlsym(RTLD_NEXT, "drmHandleEvent");
}

void plumos_rgds_3ds_set_menu(bool active)
{
    atomic_store(&menu_active, active);
}

void plumos_rgds_3ds_set_half_rate(bool active)
{
    atomic_store(&half_rate, active);
    atomic_store(&paced_target, 0);
}

uint64_t plumos_rgds_3ds_half_rate_slot(void)
{
    const int fd = atomic_load(&display_fd);
    uint64_t sequence, timestamp;
    if (!atomic_load(&half_rate) || fd < 0 ||
        drmCrtcGetSequence(fd, atomic_load(&timing_crtc), &sequence, &timestamp) != 0)
        return 0;
    return sequence / 2 + 1;
}

static bool get_properties(int fd, struct plane *plane)
{
    drmModeObjectPropertiesPtr props =
        drmModeObjectGetProperties(fd, plane->id, DRM_MODE_OBJECT_PLANE);
    if (!props)
        return false;
    for (uint32_t i = 0; i < props->count_props; ++i) {
        drmModePropertyPtr prop = drmModeGetProperty(fd, props->props[i]);
        if (!prop)
            continue;
        for (unsigned j = 0; j < N_FIELDS; ++j) {
            if (!strcmp(prop->name, property_names[j]))
                plane->prop[j] = prop->prop_id;
        }
        drmModeFreeProperty(prop);
    }
    drmModeFreeObjectProperties(props);
    for (unsigned j = 0; j < FENCE; ++j) {
        if (!plane->prop[j])
            return false;
    }
    return true;
}

static uint32_t connector_crtc(int fd, drmModeResPtr res, uint32_t number)
{
    uint32_t result = 0;
    for (int i = 0; i < res->count_connectors && !result; ++i) {
        drmModeConnectorPtr connector = drmModeGetConnectorCurrent(fd, res->connectors[i]);
        if (!connector)
            continue;
        if (connector->connection == DRM_MODE_CONNECTED &&
            connector->connector_type == DRM_MODE_CONNECTOR_DSI &&
            connector->connector_type_id == number) {
            drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(
                    fd, connector->connector_id, DRM_MODE_OBJECT_CONNECTOR);
            if (props) {
                for (uint32_t j = 0; j < props->count_props; ++j) {
                    drmModePropertyPtr prop = drmModeGetProperty(fd, props->props[j]);
                    if (prop && !strcmp(prop->name, "CRTC_ID"))
                        result = props->prop_values[j];
                    drmModeFreeProperty(prop);
                }
                drmModeFreeObjectProperties(props);
            }
        }
        drmModeFreeConnector(connector);
    }
    return result;
}

static bool configure(int fd)
{
    drmModeResPtr res = drmModeGetResources(fd);
    drmModePlaneResPtr planes = drmModeGetPlaneResources(fd);
    bool ready = false;
    if (!res || !planes)
        goto done;

    upper = (struct plane){ .crtc = connector_crtc(fd, res, 1) };
    lower = (struct plane){ .crtc = connector_crtc(fd, res, 2) };
    if (!upper.crtc || !lower.crtc || upper.crtc == lower.crtc)
        goto done;

    for (size_t i = 0; i < pending.count && !upper.id; ++i) {
        const struct item *entry = &pending.items[i];
        drmModePropertyPtr prop = drmModeGetProperty(fd, entry->property);
        if (prop && entry->value && !strcmp(prop->name, "FB_ID")) {
            struct plane p = { .id = entry->object, .crtc = upper.crtc };
            if (get_properties(fd, &p))
                upper = p;
        }
        drmModeFreeProperty(prop);
    }

    for (uint32_t i = 0; i < planes->count_planes && !lower.id; ++i) {
        drmModePlanePtr candidate = drmModeGetPlane(fd, planes->planes[i]);
        if (!candidate)
            continue;
        for (int bit = 0; bit < res->count_crtcs && bit < 32 && !lower.id; ++bit) {
            if (res->crtcs[bit] == lower.crtc && (candidate->possible_crtcs & (1U << bit)) &&
                candidate->plane_id != upper.id &&
                (!candidate->crtc_id || candidate->crtc_id == lower.crtc)) {
                struct plane p = { .id = candidate->plane_id, .crtc = lower.crtc, .pipe = bit };
                if (get_properties(fd, &p))
                    lower = p;
            }
        }
        drmModeFreePlane(candidate);
    }
    ready = upper.id && lower.id && upper.id != lower.id;
    for (int i = 0; i < res->count_crtcs; ++i) {
        if (res->crtcs[i] == upper.crtc)
            upper.pipe = i;
    }
done:
    drmModeFreeResources(res);
    drmModeFreePlaneResources(planes);
    if (ready) {
        atomic_store(&timing_crtc, upper.crtc);
        atomic_store(&display_fd, fd);
    }
    return ready;
}

int drmModeAtomicAddProperty(drmModeAtomicReqPtr req, uint32_t object, uint32_t property,
                            uint64_t value)
{
    if (pending.request != req) {
        pending.request = req;
        pending.count = 0;
        pending.overflow = false;
    }
    if (pending.count == sizeof(pending.items) / sizeof(*pending.items))
        pending.overflow = true;
    else
        pending.items[pending.count++] = (struct item){ object, property, value };
    return next_add(req, object, property, value);
}

static bool add_plane(drmModeAtomicReqPtr req, const struct plane *plane,
                      const uint64_t values[N_FIELDS])
{
    for (unsigned i = 0; i < N_FIELDS; ++i) {
        if (plane->prop[i] && next_add(req, plane->id, plane->prop[i], values[i]) < 0)
            return false;
    }
    return true;
}

static bool integer_scanout(int fd, uint32_t fb)
{
    // Framebuffer IDs can be reused when the swapchain changes dimensions.
    drmModeFB2 *info = drmModeGetFB2(fd, fb);
    if (!info)
        return false;
    const bool integer = info->width == RGDS_3DS_PANEL_WIDTH &&
                         info->height == RGDS_3DS_INTEGER_ATLAS_HEIGHT;
    // The display swapchain uses a single-plane RGB framebuffer.
    if (info->handles[0]) {
        struct drm_gem_close close_handle = {.handle = info->handles[0]};
        drmIoctl(fd, DRM_IOCTL_GEM_CLOSE, &close_handle);
    }
    drmModeFreeFB2(info);
    return integer;
}

static bool wait_for_sequence(int fd, const struct plane *plane, uint64_t sequence)
{
    drmVBlank wait = {0};
    wait.request.type = DRM_VBLANK_ABSOLUTE | (plane->pipe << DRM_VBLANK_HIGH_CRTC_SHIFT);
    wait.request.sequence = (uint32_t)sequence;
    return drmWaitVBlank(fd, &wait) == 0;
}

static uint64_t pace_half_rate_commit(int fd)
{
    uint64_t upper_sequence, upper_time, lower_sequence, lower_time;
    if (drmCrtcGetSequence(fd, upper.crtc, &upper_sequence, &upper_time) != 0)
        return 0;

    // Submit after the odd vblank so the next flip lands on an even vblank.
    // The lower LCD runs slightly out of phase, so let its boundary pass as well.
    const uint64_t previous = atomic_load(&paced_target);
    uint64_t target = (upper_sequence & ~UINT64_C(1)) + 2;
    if (target <= previous)
        target = previous + 2;
    if (upper_sequence < target - 1 &&
        (!wait_for_sequence(fd, &upper, target - 1) ||
         drmCrtcGetSequence(fd, upper.crtc, &upper_sequence, &upper_time) != 0))
        return 0;
    if (drmCrtcGetSequence(fd, lower.crtc, &lower_sequence, &lower_time) == 0 &&
        lower_time < upper_time)
        (void)wait_for_sequence(fd, &lower, lower_sequence + 1);
    return target;
}

int drmModeAtomicCommit(int fd, const drmModeAtomicReqPtr req, uint32_t flags, void *data)
{
    uint32_t fb = 0;
    uint64_t fence = (uint64_t)-1;
    const bool tracked = pending.request == req && !pending.overflow;
    pending.request = NULL;
    if (!tracked || !(flags & DRM_MODE_PAGE_FLIP_EVENT) || fd == failed_fd)
        return next_commit(fd, req, flags, data);

    if (atomic_load(&display_fd) != fd && !configure(fd)) {
        failed_fd = fd;
        fprintf(stderr, "[RGDS 3DS] LCD mapping unavailable: DSI-1 %u/%u DSI-2 %u/%u\n",
                upper.crtc, upper.id, lower.crtc, lower.id);
        return next_commit(fd, req, flags, data);
    }

    drmModeAtomicReqPtr split = drmModeAtomicAlloc();
    if (!split)
        return next_commit(fd, req, flags, data);

    bool complete = true;
    for (size_t i = 0; i < pending.count; ++i) {
        const struct item *entry = &pending.items[i];
        if (entry->object == upper.id) {
            if (entry->property == upper.prop[FB])
                fb = entry->value;
            if (entry->property == upper.prop[FENCE])
                fence = entry->value;
            unsigned field;
            for (field = 0; field < N_FIELDS; ++field) {
                if (entry->property == upper.prop[field])
                    break;
            }
            if (field < N_FIELDS)
                continue;
        }
        if (next_add(split, entry->object, entry->property, entry->value) < 0)
            complete = false;
    }

    const bool menu = atomic_load(&menu_active);
    const bool integer = !menu && fb && integer_scanout(fd, fb);
    const unsigned top_x = (RGDS_3DS_PANEL_WIDTH - RGDS_3DS_TOP_WIDTH) / 2;
    const unsigned bottom_x = (RGDS_3DS_PANEL_WIDTH - RGDS_3DS_BOTTOM_WIDTH) / 2;
    const unsigned integer_y = (RGDS_3DS_PANEL_HEIGHT - RGDS_3DS_SCREEN_HEIGHT) / 2;
    const uint64_t top[N_FIELDS] = {
        fb, upper.crtc, (menu ? 0U : top_x) << 16, 0,
        (menu ? RGDS_3DS_PANEL_WIDTH : RGDS_3DS_TOP_WIDTH) << 16,
        (menu ? RGDS_3DS_PANEL_HEIGHT : RGDS_3DS_SCREEN_HEIGHT) << 16,
        integer ? top_x : 0, menu ? 0 : integer ? integer_y : 48,
        integer ? RGDS_3DS_TOP_WIDTH : RGDS_3DS_PANEL_WIDTH,
        menu ? RGDS_3DS_PANEL_HEIGHT : integer ? RGDS_3DS_SCREEN_HEIGHT : 384, fence
    };
    const uint64_t bottom[N_FIELDS] = {
        fb, lower.crtc, (integer ? 0U : bottom_x) << 16, RGDS_3DS_SCREEN_HEIGHT << 16,
        (integer ? RGDS_3DS_PANEL_WIDTH : RGDS_3DS_BOTTOM_WIDTH) << 16,
        (integer ? RGDS_3DS_PANEL_HEIGHT : RGDS_3DS_SCREEN_HEIGHT) << 16,
        0, 0, RGDS_3DS_PANEL_WIDTH, RGDS_3DS_PANEL_HEIGHT, fence
    };
    int result = -1;
    int error = 0;
    uint64_t target = 0;
    if (complete && fb && add_plane(split, &upper, top)) {
        if (menu) {
            complete = next_add(split, lower.id, lower.prop[FB], 0) >= 0 &&
                       next_add(split, lower.id, lower.prop[CRTC], 0) >= 0;
        } else {
            complete = add_plane(split, &lower, bottom);
        }
        if (complete) {
            if (!menu && atomic_load(&half_rate))
                target = pace_half_rate_commit(fd);
            /* The WSI can recycle this buffer only after both panels finish. */
            atomic_store(&seen_flips, 0);
            atomic_store(&expected_flips, (!menu || lower_enabled) ? 3 : 1);
            for (unsigned retry = 0; retry < 5; ++retry) {
                result = next_commit(fd, split, flags, data);
                error = result ? errno : 0;
                if (error != EBUSY)
                    break;
                nanosleep(&(struct timespec){ .tv_nsec = 1000000 }, NULL);
            }
        }
    }
    drmModeAtomicFree(split);
    if (result == 0) {
        if (target)
            atomic_store(&paced_target, target);
        lower_enabled = !menu;
        if (!announced) {
            fprintf(stderr, "[RGDS 3DS] Shared Vulkan framebuffer on DSI-1 CRTC %u plane %u and DSI-2 CRTC %u plane %u\n",
                    upper.crtc, upper.id, lower.crtc, lower.id);
            announced = true;
        }
        return result;
    }
    atomic_store(&expected_flips, 0);
    if (fb && error != EBUSY) {
        failed_fd = fd;
        fprintf(stderr, "[RGDS 3DS] Dual LCD atomic commit failed: %s\n",
                error ? strerror(error) : "could not assemble request");
    }
    if (error == EBUSY) {
        errno = error;
        return result;
    }
    return next_commit(fd, req, flags, data);
}

static void page_flip(int fd, unsigned frame, unsigned sec, unsigned usec,
                      unsigned crtc, void *data)
{
    const unsigned expect = atomic_load(&expected_flips);
    if (expect) {
        unsigned bit = crtc == lower.crtc ? 2 : 1;
        unsigned observed = atomic_fetch_or(&seen_flips, bit) | bit;
        if ((observed & expect) != expect)
            return;
        atomic_store(&expected_flips, 0);
    } else if (crtc == lower.crtc) {
        return;
    }
    if (event_handler->version >= 3 && event_handler->page_flip_handler2)
        event_handler->page_flip_handler2(fd, frame, sec, usec, upper.crtc, data);
    else if (event_handler->page_flip_handler)
        event_handler->page_flip_handler(fd, frame, sec, usec, data);
}

int drmHandleEvent(int fd, drmEventContextPtr context)
{
    if (!context || context->version < 2 || atomic_load(&display_fd) != fd)
        return next_event(fd, context);
    drmEventContext wrapped = {
        .version = context->version >= 4 ? 4 : 3,
        .vblank_handler = context->vblank_handler,
        .page_flip_handler2 = page_flip,
        .sequence_handler = context->version >= 4 ? context->sequence_handler : NULL
    };
    event_handler = context;
    int result = next_event(fd, &wrapped);
    event_handler = NULL;
    return result;
}
