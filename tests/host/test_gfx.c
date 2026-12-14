/* Host tests for libgfx (ADR 0011): pixels checked one by one. */

#include <stdio.h>

#include "gfx.h"

static int checks, failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        checks++;                                                         \
        if (!(cond)) {                                                    \
            failures++;                                                   \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                 \
    } while (0)

#define W 32
#define H 24
static uint32_t px[W * H];
static struct gfx_surface s = { .px = px, .w = W, .h = H, .stride = W };

static uint32_t at(int x, int y) { return px[y * W + x]; }

static void clear(uint32_t c)
{
    for (int i = 0; i < W * H; i++) {
        px[i] = c;
    }
}

static int count(uint32_t c)
{
    int n = 0;
    for (int i = 0; i < W * H; i++) {
        n += px[i] == c;
    }
    return n;
}

int main(void)
{
    const uint32_t red = GFX_RGB(255, 0, 0), black = GFX_RGB(0, 0, 0), white = GFX_RGB(255, 255, 255);

    /* Fill and clipping. */
    clear(black);
    gfx_fill(&s, 2, 3, 4, 5, red);
    CHECK(count(red) == 20);
    CHECK(at(2, 3) == red && at(5, 7) == red && at(6, 7) == black && at(2, 8) == black);
    clear(black);
    gfx_fill(&s, -10, -10, 15, 12, red); /* clipped to 5 x 2 */
    CHECK(count(red) == 10);
    gfx_fill(&s, W - 2, H - 1, 100, 100, red); /* 2 x 1 more */
    CHECK(count(red) == 12);
    gfx_fill(&s, W, 0, 5, 5, white); /* fully outside */
    gfx_fill(&s, 0, 0, 0, 5, white); /* empty */
    CHECK(count(white) == 0);

    /* Blending (premultiplied source over). */
    CHECK(gfx_blend(black, red) == red);
    CHECK(gfx_blend(red, 0x00000000u) == red);
    uint32_t half_white = 0x80808080u; /* 50% white, premultiplied */
    uint32_t b = gfx_blend(black, half_white);
    CHECK((b & 0xFF) == 0x80 && ((b >> 8) & 0xFF) == 0x80 && ((b >> 16) & 0xFF) == 0x80);
    CHECK(b >> 24 == 0xFF);
    uint32_t w2 = gfx_blend(white, half_white);
    CHECK((w2 & 0x00FFFFFFu) == 0x00FFFFFFu); /* saturates, no wrap */
    uint32_t mix = gfx_blend(red, half_white);
    CHECK(((mix >> 16) & 0xFF) == 0xFF && ((mix >> 8) & 0xFF) == 0x80);

    /* Outline: perimeter only. */
    clear(black);
    gfx_rect_outline(&s, 1, 1, 10, 6, red);
    CHECK(count(red) == 2 * 10 + 2 * 4);
    CHECK(at(5, 4) == black);

    /* Rounded rectangle: corners cut, middle and edges filled. */
    clear(black);
    gfx_round_rect(&s, 0, 0, 20, 12, 4, red);
    CHECK(at(0, 0) == black && at(19, 0) == black && at(0, 11) == black && at(19, 11) == black);
    CHECK(at(10, 0) == red && at(0, 6) == red && at(10, 6) == red && at(19, 6) == red);
    CHECK(count(red) < 20 * 12 && count(red) > 20 * 12 - 4 * 16);

    /* Lines hit both ends; a diagonal has one pixel per column. */
    clear(black);
    gfx_line(&s, 0, 0, 9, 9, red);
    CHECK(count(red) == 10 && at(0, 0) == red && at(9, 9) == red && at(5, 5) == red);
    clear(black);
    gfx_line(&s, 20, 3, 2, 3, red);
    CHECK(count(red) == 19);

    /* Circle is symmetric and the right size. */
    clear(black);
    gfx_circle(&s, 15, 12, 5, red);
    CHECK(at(15, 12) == red && at(10, 12) == red && at(20, 12) == red && at(15, 7) == red && at(15, 17) == red);
    CHECK(at(21, 12) == black && at(10, 7) == black);

    /* Ring: hollow, both edges reached; blending keeps translucency. */
    clear(black);
    gfx_ring(&s, 15, 12, 8, 2, red);
    CHECK(at(15, 12) == black && at(7, 12) == red && at(23, 12) == red && at(15, 4) == red && at(9, 12) == black);
    clear(black);
    gfx_circle(&s, 15, 12, 3, half_white);
    CHECK((at(15, 12) & 0xFF) == 0x80);

    /* Gradient ends on the exact colors. */
    gfx_gradient(&s, 0, 0, W, H, black, white);
    CHECK(at(0, 0) == black && at(W - 1, H - 1) == white);
    CHECK(((at(0, H / 2) >> 16) & 0xFF) > 0x60 && ((at(0, H / 2) >> 16) & 0xFF) < 0xA0);

    /* Blit: copy and blend, clipped. */
    uint32_t spx[4] = { red, red, 0x00000000u, half_white };
    struct gfx_surface src = { .px = spx, .w = 2, .h = 2, .stride = 2 };
    clear(black);
    gfx_blit(&s, 3, 4, &src, 0);
    CHECK(at(3, 4) == red && at(4, 4) == red && at(3, 5) == 0 && at(4, 5) == half_white);
    clear(black);
    gfx_blit(&s, 3, 4, &src, 1);
    CHECK(at(3, 5) == black && (at(4, 5) & 0xFF) == 0x80);
    clear(black);
    gfx_blit(&s, -1, -1, &src, 0); /* only the bottom-right pixel lands */
    CHECK(at(0, 0) == half_white && count(black) == W * H - 1);

    /* Text: 'I' and 'H' draw pixels inside their cell only, scale works. */
    clear(black);
    int end = gfx_text(&s, 0, 0, "H", white, 1);
    CHECK(end == 8);
    CHECK(count(white) > 10 && count(white) < 40);
    int n1 = count(white);
    int outside = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            outside += (x >= 8 || y >= 8) && at(x, y) != black;
        }
    }
    CHECK(outside == 0);
    clear(black);
    gfx_text(&s, 0, 0, "H", white, 2);
    CHECK(count(white) == 4 * n1);
    CHECK(gfx_text_width("abc", 3) == 72);

    /* Clip rectangle and union. */
    clear(black);
    s.has_clip = 1;
    s.clip = (struct gfx_rect){ 4, 4, 3, 2 };
    gfx_fill(&s, 0, 0, W, H, red);
    gfx_line(&s, 0, 5, 30, 5, white);
    CHECK(count(red) == 3 && count(white) == 3 && at(4, 4) == red && at(6, 5) == white && at(7, 5) == black);
    s.has_clip = 0;
    struct gfx_rect u = gfx_union((struct gfx_rect){ 2, 3, 4, 4 }, (struct gfx_rect){ 10, 1, 2, 2 });
    CHECK(u.x == 2 && u.y == 1 && u.w == 10 && u.h == 6);
    u = gfx_union((struct gfx_rect){ 0, 0, 0, 0 }, (struct gfx_rect){ 5, 6, 7, 8 });
    CHECK(u.x == 5 && u.y == 6 && u.w == 7 && u.h == 8);

    printf("gfx tests: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
