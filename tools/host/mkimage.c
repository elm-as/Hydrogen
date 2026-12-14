/* mkimage: convert a PNG, JPEG or GIF (animated too) into .himg, scaled
 * down to fit max_w x max_h (box filter, aspect kept).
 * Usage: mkimage <in> <out.himg> <max_w> <max_h>
 * Decoding is done by stb_image (third_party/stb, host only). */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#include "stb_image.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <hydrogen/himg.h>

static uint32_t pack(const unsigned *acc, unsigned n)
{
    unsigned r = acc[0] / n, g = acc[1] / n, b = acc[2] / n, a = acc[3] / n;
    /* premultiply */
    r = r * a / 255;
    g = g * a / 255;
    b = b * a / 255;
    return (uint32_t)a << 24 | r << 16 | g << 8 | b;
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: mkimage <in> <out.himg> <max_w> <max_h>\n");
        return 2;
    }
    int max_w = atoi(argv[3]), max_h = atoi(argv[4]);
    FILE *f = fopen(argv[1], "rb");
    if (f == NULL) {
        perror(argv[1]);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc((size_t)size);
    if (data == NULL || fread(data, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "mkimage: cannot read %s\n", argv[1]);
        return 1;
    }
    fclose(f);

    int w, h, frames = 1, comp, *delays = NULL;
    unsigned char *px;
    if (size > 3 && data[0] == 'G' && data[1] == 'I' && data[2] == 'F') {
        px = stbi_load_gif_from_memory(data, (int)size, &delays, &w, &h, &frames, &comp, 4);
    } else {
        px = stbi_load_from_memory(data, (int)size, &w, &h, &comp, 4);
    }
    if (px == NULL) {
        fprintf(stderr, "mkimage: %s: %s\n", argv[1], stbi_failure_reason());
        return 1;
    }
    if (frames > HIMG_MAX_FRAMES) {
        frames = HIMG_MAX_FRAMES;
    }
    /* Integer scale factor: the smallest k with w/k <= max_w and h/k <= max_h. */
    int k = 1;
    while (w / k > max_w || h / k > max_h) {
        k++;
    }
    int ow = w / k, oh = h / k;
    struct himg_header hd = { HIMG_MAGIC, HIMG_VERSION, (uint32_t)ow, (uint32_t)oh, (uint32_t)frames,
                              frames > 1 && delays != NULL ? (uint32_t)(delays[0] > 0 ? delays[0] : 100) : 0 };
    FILE *out = fopen(argv[2], "wb");
    if (out == NULL) {
        perror(argv[2]);
        return 1;
    }
    fwrite(&hd, sizeof hd, 1, out);
    for (int fr = 0; fr < frames; fr++) {
        const unsigned char *base = px + (size_t)fr * w * h * 4;
        for (int y = 0; y < oh; y++) {
            for (int x = 0; x < ow; x++) {
                unsigned acc[4] = { 0, 0, 0, 0 };
                for (int j = 0; j < k; j++) {
                    for (int i = 0; i < k; i++) {
                        const unsigned char *p = base + ((size_t)(y * k + j) * w + (x * k + i)) * 4;
                        for (int c = 0; c < 4; c++) {
                            acc[c] += p[c];
                        }
                    }
                }
                uint32_t v = pack(acc, (unsigned)(k * k));
                fwrite(&v, 4, 1, out);
            }
        }
    }
    fclose(out);
    printf("mkimage: %s -> %s (%dx%d, %d frame(s))\n", argv[1], argv[2], ow, oh, frames);
    stbi_image_free(px);
    free(delays);
    free(data);
    return 0;
}
