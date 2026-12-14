/* .himg: Hydrogen's raw image format (ADR 0011). Made at build time by
 * tools/host/mkimage from PNG, JPEG or GIF, and written by paint.
 * Little endian. After the header: `frames` frames of width x height
 * pixels, 0xAARRGGBB with premultiplied alpha, rows top to bottom. */
#ifndef HYDROGEN_HIMG_H
#define HYDROGEN_HIMG_H

#include <stdint.h>

#define HIMG_MAGIC   0x474D4948u /* "HIMG" */
#define HIMG_VERSION 1
#define HIMG_MAX_SIDE 2048
#define HIMG_MAX_FRAMES 64

struct himg_header {
    uint32_t magic;
    uint32_t version;
    uint32_t width, height;
    uint32_t frames;
    uint32_t delay_ms; /* between frames, 0 for a still image */
};

/* Checks a header against the size of the whole file. Returns 1 if valid. */
static inline int himg_valid(const struct himg_header *h, uint64_t file_size)
{
    if (h->magic != HIMG_MAGIC || h->version != HIMG_VERSION || h->width == 0 || h->height == 0 ||
        h->width > HIMG_MAX_SIDE || h->height > HIMG_MAX_SIDE || h->frames == 0 ||
        h->frames > HIMG_MAX_FRAMES) {
        return 0;
    }
    uint64_t need = sizeof *h + (uint64_t)h->width * h->height * 4 * h->frames;
    return file_size == need;
}

#endif
