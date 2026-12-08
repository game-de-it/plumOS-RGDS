#include <fcntl.h>
#include <linux/dma-buf.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

struct scanout {
    drmModeFB2 *fb;
    size_t offset, end;
    unsigned width, height;
};

static struct scanout read_scanout(int fd, uint32_t crtc_id)
{
    struct scanout out = {0};
    drmModeCrtc *crtc = drmModeGetCrtc(fd, crtc_id);
    if (!crtc)
        return out;
    if (crtc->mode_valid && crtc->buffer_id)
        out.fb = drmModeGetFB2(fd, crtc->buffer_id);
    if (out.fb && !out.fb->modifier && out.fb->handles[0] &&
        out.fb->pixel_format == DRM_FORMAT_XRGB8888 &&
        out.fb->pitches[0] >= (size_t)out.fb->width * 4 &&
        (size_t)crtc->x + crtc->width <= out.fb->width &&
        (size_t)crtc->y + crtc->height <= out.fb->height &&
        crtc->width && crtc->height) {
        out.width = crtc->width;
        out.height = crtc->height;
        out.offset = out.fb->offsets[0] + (size_t)crtc->y * out.fb->pitches[0] +
                     (size_t)crtc->x * 4;
        out.end = out.offset + (size_t)(out.height - 1) * out.fb->pitches[0] +
                  (size_t)out.width * 4;
    }
    drmModeFreeCrtc(crtc);
    return out;
}

static int clear_scanout(int fd, const struct scanout *out)
{
    int buffer;
    if (drmPrimeHandleToFD(fd, out->fb->handles[0], DRM_CLOEXEC | DRM_RDWR, &buffer)) {
        perror("lower LCD framebuffer export");
        return 1;
    }
    int result = 1;
    void *map = mmap(NULL, out->end, PROT_READ | PROT_WRITE, MAP_SHARED, buffer, 0);
    if (map == MAP_FAILED) {
        perror("lower LCD framebuffer map");
    } else {
        struct dma_buf_sync sync = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE};
        if (!ioctl(buffer, DMA_BUF_IOCTL_SYNC, &sync)) {
            for (unsigned y = 0; y < out->height; ++y)
                memset((char *)map + out->offset + (size_t)y * out->fb->pitches[0],
                       0, (size_t)out->width * 4);
            sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
            result = ioctl(buffer, DMA_BUF_IOCTL_SYNC, &sync) != 0;
        }
        if (result)
            perror("lower LCD framebuffer sync");
        munmap(map, out->end);
    }
    close(buffer);
    return result;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    int fd = open(argv[1], O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        perror(argv[1]);
        return 1;
    }
    drmModeRes *resources = drmModeGetResources(fd);
    struct scanout panels[2] = {0};
    for (int i = 0; resources && i < resources->count_connectors; ++i) {
        drmModeConnector *connector = drmModeGetConnector(fd, resources->connectors[i]);
        if (!connector)
            continue;
        if (connector->connector_type == DRM_MODE_CONNECTOR_DSI &&
            connector->connector_type_id >= 1 && connector->connector_type_id <= 2 &&
            connector->encoder_id) {
            drmModeEncoder *encoder = drmModeGetEncoder(fd, connector->encoder_id);
            if (encoder && encoder->crtc_id)
                panels[connector->connector_type_id - 1] = read_scanout(fd, encoder->crtc_id);
            if (encoder)
                drmModeFreeEncoder(encoder);
        }
        drmModeFreeConnector(connector);
    }
    struct scanout *upper = &panels[0], *lower = &panels[1];
    int result = 1;
    if (!lower->end) {
        fprintf(stderr, "no active XRGB8888 scanout on DSI-2\n");
    } else if (upper->fb && upper->fb->handles[0] == lower->fb->handles[0] &&
               (!upper->end || (upper->offset < lower->end && lower->offset < upper->end))) {
        fprintf(stderr, "DSI-2 scanout overlaps DSI-1\n");
    } else {
        result = clear_scanout(fd, lower);
        if (!result)
            printf("cleared DSI-2 boot logo (%ux%u)\n", lower->width, lower->height);
    }
    for (unsigned i = 0; i < 2; ++i)
        if (panels[i].fb)
            drmModeFreeFB2(panels[i].fb);
    if (resources)
        drmModeFreeResources(resources);
    close(fd);
    return result;
}
