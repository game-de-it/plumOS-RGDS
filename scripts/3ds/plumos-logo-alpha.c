/* Encode the existing plumOS wordmark as the 110x112 alpha texture used by
 * Pocket Native 0.6.6. Its renderer supplies the foreground color. */
#include <png.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    png_image image = { .version = PNG_IMAGE_VERSION };
    if (argc != 2 || !png_image_begin_read_from_file(&image, argv[1]))
        return 1;
    if (image.width != 640 || image.height != 480)
        return 1;
    image.format = PNG_FORMAT_RGBA;
    unsigned char *pixels = malloc(PNG_IMAGE_SIZE(image));
    if (!pixels || !png_image_finish_read(&image, NULL, pixels, 0, NULL))
        return 1;
    /* Sample the 550x200 logo area at 5:1, centered in the original slot. */
    unsigned char texture[4 + 110 * 112] = {110, 0, 112, 0};
    for (int y = 0; y < 40; y++) {
        for (int x = 0; x < 110; x++) {
            int sum = 0;
            for (int j = 0; j < 5; j++) {
                for (int i = 0; i < 5; i++) {
                    const unsigned char *p = pixels + 4 * ((140 + 5*y + j)*640 + 45 + 5*x + i);
                    int peak = p[0] > p[1] ? p[0] : p[1];
                    if (p[2] > peak) peak = p[2];
                    if (peak > 96) sum += p[3];
                }
            }
            texture[4 + (36 + y)*110 + x] = (sum + 12) / 25;
        }
    }
    free(pixels);
    png_image_free(&image);
    return fwrite(texture, 1, sizeof texture, stdout) == sizeof texture ? 0 : 1;
}
