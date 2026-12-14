/* libgfx: software drawing on 32-bit surfaces (ADR 0011).
 * Pixels are 0xAARRGGBB, alpha premultiplied. No dependency on the
 * system: the same code runs in host tests. */
#ifndef HYDROGEN_GFX_H
#define HYDROGEN_GFX_H

#include <stdint.h>

struct gfx_rect {
    int x, y, w, h;
};

struct gfx_surface {
    uint32_t *px;
    int w, h;
    int stride; /* in pixels */
    /* When has_clip is set, drawing only touches pixels inside clip. */
    int has_clip;
    struct gfx_rect clip;
};

/* Union of two rectangles (an empty one, w or h <= 0, is ignored). */
struct gfx_rect gfx_union(struct gfx_rect a, struct gfx_rect b);

#define GFX_RGB(r, g, b) (0xFF000000u | ((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

/* Clip r to the surface; returns 0 if nothing is left. */
int gfx_clip(const struct gfx_surface *s, struct gfx_rect *r);

void gfx_fill(struct gfx_surface *s, int x, int y, int w, int h, uint32_t color);
/* Source-over blend of a premultiplied color. */
uint32_t gfx_blend(uint32_t dst, uint32_t src);
void gfx_fill_blend(struct gfx_surface *s, int x, int y, int w, int h, uint32_t color);
void gfx_rect_outline(struct gfx_surface *s, int x, int y, int w, int h, uint32_t color);
/* Filled rectangle with rounded corners of radius r. */
void gfx_round_rect(struct gfx_surface *s, int x, int y, int w, int h, int r, uint32_t color);
void gfx_line(struct gfx_surface *s, int x0, int y0, int x1, int y1, uint32_t color);
/* Filled disc, blended (premultiplied color). */
void gfx_circle(struct gfx_surface *s, int cx, int cy, int r, uint32_t color);
/* Ring of the given thickness (pixels whose distance d is r - t < d <= r), blended. */
void gfx_ring(struct gfx_surface *s, int cx, int cy, int r, int t, uint32_t color);
/* Vertical gradient from top to bottom color (opaque). */
void gfx_gradient(struct gfx_surface *s, int x, int y, int w, int h, uint32_t top, uint32_t bottom);
/* Copy src (blended if `blend`) with its top-left corner at (x, y). */
void gfx_blit(struct gfx_surface *dst, int x, int y, const struct gfx_surface *src, int blend);

/* 8x8 bitmap text, scaled; returns the x after the last glyph. '\n' is
 * not handled. */
int gfx_text(struct gfx_surface *s, int x, int y, const char *text, uint32_t color, int scale);
int gfx_text_width(const char *text, int scale);

#endif
