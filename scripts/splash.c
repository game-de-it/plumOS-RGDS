#include <signal.h>
#include "plumos_fbdev_renderer.h"

enum { asset_width = 640, asset_height = 480 };
static uint32_t pixels[asset_height][asset_width];
static volatile sig_atomic_t stopped;

static void stop(int signal_number)
{
    (void)signal_number;
    stopped = 1;
}

int main(int argc, char **argv)
{
    struct plumos_fbdev_renderer renderer;
    char error[192] = {0};
    if (argc != 3)
        return 2;
    FILE *asset = fopen(argv[1], "rb");
    if (!asset)
        return 1;
    int complete = fread(pixels, 1, sizeof(pixels), asset) == sizeof(pixels);
    fclose(asset);
    if (!complete)
        return 1;
    if (!plumos_fbdev_renderer_init(&renderer, NULL, error, sizeof(error))) {
        fprintf(stderr, "plumOS splash: %s\n", error);
        return 1;
    }
    for (unsigned int y = 0; y < renderer.var.yres; ++y) {
        for (unsigned int x = 0; x < renderer.var.xres; ++x) {
            uint32_t color = pixels[y * asset_height / renderer.var.yres]
                                   [x * asset_width / renderer.var.xres];
            plumos_fbdev_put_pixel(&renderer, x, y, color & 0xffffff);
        }
    }
    int presented = plumos_fbdev_present(&renderer);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    int duration = atoi(argv[2]);
    while (presented && !stopped && duration-- > 0)
        sleep(1);
    plumos_fbdev_renderer_shutdown(&renderer);
    return presented ? 0 : 1;
}
