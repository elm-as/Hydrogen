#include "gfx.h"

#include "console/font.h"

static int min_i(int a, int b) { return a < b ? a : b; }
static int max_i(int a, int b) { return a > b ? a : b; }

struct gfx_rect gfx_union(struct gfx_rect a, struct gfx_rect b)
{
    if (a.w <= 0 || a.h <= 0) {
        return b;
    }
    if (b.w <= 0 || b.h <= 0) {
        return a;
    }
    int x0 = min_i(a.x, b.x), y0 = min_i(a.y, b.y);
    int x1 = max_i(a.x + a.w, b.x + b.w), y1 = max_i(a.y + a.h, b.y + b.h);
    return (struct gfx_rect){ x0, y0, x1 - x0, y1 - y0 };
}

int gfx_clip(const struct gfx_surface *s, struct gfx_rect *r)
{
    int x0 = max_i(r->x, 0), y0 = max_i(r->y, 0);
    int x1 = min_i(r->x + r->w, s->w), y1 = min_i(r->y + r->h, s->h);
    if (s->has_clip) {
        x0 = max_i(x0, s->clip.x);
        y0 = max_i(y0, s->clip.y);
        x1 = min_i(x1, s->clip.x + s->clip.w);
        y1 = min_i(y1, s->clip.y + s->clip.h);
    }
    if (x1 <= x0 || y1 <= y0) {
        return 0;
    }
    r->x = x0;
    r->y = y0;
    r->w = x1 - x0;
    r->h = y1 - y0;
    return 1;
}

void gfx_fill(struct gfx_surface *s, int x, int y, int w, int h, uint32_t color)
{
    struct gfx_rect r = { x, y, w, h };
    if (!gfx_clip(s, &r)) {
        return;
    }
    for (int j = 0; j < r.h; j++) {
        uint32_t *row = s->px + (r.y + j) * s->stride + r.x;
        for (int i = 0; i < r.w; i++) {
            row[i] = color;
        }
    }
}

uint32_t gfx_blend(uint32_t dst, uint32_t src)
{
    uint32_t a = src >> 24;
    if (a == 255) {
        return src;
    }
    if (a == 0) {
        return dst;
    }
    uint32_t inv = 255 - a;
    uint32_t rb = ((dst & 0x00FF00FFu) * inv + 0x00800080u) >> 8 & 0x00FF00FFu;
    uint32_t ag = (((dst >> 8) & 0x00FF00FFu) * inv + 0x00800080u) & 0xFF00FF00u;
    uint32_t out = rb | ag;
    /* Add the premultiplied source per channel, saturating. */
    uint32_t res = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        uint32_t c = ((out >> sh) & 0xFF) + ((src >> sh) & 0xFF);
        res |= (c > 255 ? 255 : c) << sh;
    }
    return res;
}

void gfx_fill_blend(struct gfx_surface *s, int x, int y, int w, int h, uint32_t color)
{
    struct gfx_rect r = { x, y, w, h };
    if (!gfx_clip(s, &r)) {
        return;
    }
    for (int j = 0; j < r.h; j++) {
        uint32_t *row = s->px + (r.y + j) * s->stride + r.x;
        for (int i = 0; i < r.w; i++) {
            row[i] = gfx_blend(row[i], color);
        }
    }
}

void gfx_rect_outline(struct gfx_surface *s, int x, int y, int w, int h, uint32_t color)
{
    gfx_fill(s, x, y, w, 1, color);
    gfx_fill(s, x, y + h - 1, w, 1, color);
    gfx_fill(s, x, y, 1, h, color);
    gfx_fill(s, x + w - 1, y, 1, h, color);
}

void gfx_round_rect(struct gfx_surface *s, int x, int y, int w, int h, int r, uint32_t color)
{
    if (r * 2 > w) {
        r = w / 2;
    }
    if (r * 2 > h) {
        r = h / 2;
    }
    for (int j = 0; j < h; j++) {
        int inset = 0;
        int dy = j < r ? r - j - 1 : (j >= h - r ? j - (h - r) : -1);
        if (dy >= 0) {
            /* Smallest inset whose corner pixel center is inside the circle. */
            while (inset < r) {
                int dx = r - inset - 1;
                if (dx * dx + dy * dy <= r * r) {
                    break;
                }
                inset++;
            }
        }
        gfx_fill(s, x + inset, y + j, w - 2 * inset, 1, color);
    }
}

static void plot(struct gfx_surface *s, int x, int y, uint32_t color)
{
    struct gfx_rect r = { x, y, 1, 1 };
    if (gfx_clip(s, &r)) {
        s->px[y * s->stride + x] = color;
    }
}

void gfx_line(struct gfx_surface *s, int x0, int y0, int x1, int y1, uint32_t color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? y1 - y0 : y0 - y1), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        plot(s, x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            return;
        }
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void gfx_circle(struct gfx_surface *s, int cx, int cy, int r, uint32_t color)
{
    for (int dy = -r; dy <= r; dy++) {
        int dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r) {
            dx++;
        }
        gfx_fill_blend(s, cx - dx, cy + dy, 2 * dx + 1, 1, color);
    }
}

void gfx_ring(struct gfx_surface *s, int cx, int cy, int r, int t, uint32_t color)
{
    int r2 = r * r, in2 = (r - t) * (r - t);
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            int d = dx * dx + dy * dy;
            if (d <= r2 && d > in2) {
                gfx_fill_blend(s, cx + dx, cy + dy, 1, 1, color);
            }
        }
    }
}

static uint32_t lerp(uint32_t a, uint32_t b, int t, int n)
{
    uint32_t out = 0xFF000000u;
    for (int sh = 0; sh < 24; sh += 8) {
        int ca = (int)((a >> sh) & 0xFF), cb = (int)((b >> sh) & 0xFF);
        out |= (uint32_t)(ca + (cb - ca) * t / n) << sh;
    }
    return out;
}

void gfx_gradient(struct gfx_surface *s, int x, int y, int w, int h, uint32_t top, uint32_t bottom)
{
    for (int j = 0; j < h; j++) {
        gfx_fill(s, x, y + j, w, 1, lerp(top, bottom, j, h > 1 ? h - 1 : 1));
    }
}

void gfx_blit(struct gfx_surface *dst, int x, int y, const struct gfx_surface *src, int blend)
{
    struct gfx_rect r = { x, y, src->w, src->h };
    if (!gfx_clip(dst, &r)) {
        return;
    }
    for (int j = 0; j < r.h; j++) {
        const uint32_t *in = src->px + (r.y - y + j) * src->stride + (r.x - x);
        uint32_t *out = dst->px + (r.y + j) * dst->stride + r.x;
        if (blend) {
            for (int i = 0; i < r.w; i++) {
                out[i] = gfx_blend(out[i], in[i]);
            }
        } else {
            for (int i = 0; i < r.w; i++) {
                out[i] = in[i];
            }
        }
    }
}

int gfx_text(struct gfx_surface *s, int x, int y, const char *text, uint32_t color, int scale)
{
    for (; *text != '\0'; text++) {
        const uint8_t *g = font8x8_glyph(*text);
        for (int gy = 0; gy < 8; gy++) {
            for (int gx = 0; gx < 8; gx++) {
                if (g[gy] & (1u << gx)) {
                    gfx_fill(s, x + gx * scale, y + gy * scale, scale, scale, color);
                }
            }
        }
        x += 8 * scale;
    }
    return x;
}

int gfx_text_width(const char *text, int scale)
{
    int n = 0;
    while (text[n] != '\0') {
        n++;
    }
    return n * 8 * scale;
}
