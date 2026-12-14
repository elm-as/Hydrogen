#include "console/fb.h"

#include <stddef.h>

#include "console/font.h"

/* Glyphs are 8x8, drawn at 2x on screens of at least 1024x600 and at 1x
 * below, so small windows still get a usable number of columns. */
static uint32_t scale = 2;
#define SCALE   scale
#define CELL_W  (8 * scale)
#define CELL_H  (8 * scale + 2) /* 2 px of line spacing */

static struct fb_info fb;
static bool ready;

static uint32_t text_top;
static uint32_t col, row;
static uint32_t fg = FB_COLOR_FG;
static uint32_t bg = FB_COLOR_BG;

static uint32_t pack(uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xFF;
    uint32_t g = (rgb >> 8) & 0xFF;
    uint32_t b = rgb & 0xFF;

    return (r << fb.red_shift) | (g << fb.green_shift) | (b << fb.blue_shift);
}

static volatile uint32_t *pixel_row(uint32_t y)
{
    return (volatile uint32_t *)(fb.base + (size_t)y * fb.pitch);
}

void fb_init(const struct fb_info *info)
{
    fb = *info;
    ready = true;
    scale = (fb.width >= 1024 && fb.height >= 600) ? 2 : 1;
    col = row = 0;
    text_top = 0;
    fb_fill_rect(0, 0, fb.width, fb.height, bg);
}

bool fb_ready(void)
{
    return ready;
}

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (!ready || x >= fb.width || y >= fb.height) {
        return;
    }
    if (w > fb.width - x) {
        w = fb.width - x;
    }
    if (h > fb.height - y) {
        h = fb.height - y;
    }

    uint32_t v = pack(rgb);
    for (uint32_t j = 0; j < h; j++) {
        volatile uint32_t *p = pixel_row(y + j) + x;
        for (uint32_t i = 0; i < w; i++) {
            p[i] = v;
        }
    }
}

static uint32_t cols(void)
{
    return fb.width / CELL_W;
}

static uint32_t rows(void)
{
    return (fb.height - text_top) / CELL_H;
}

static void draw_glyph(uint32_t cx, uint32_t cy, char c)
{
    const uint8_t *glyph = font8x8_glyph(c);
    uint32_t px = cx * CELL_W;
    uint32_t py = text_top + cy * CELL_H;
    uint32_t vfg = pack(fg);
    uint32_t vbg = pack(bg);

    for (uint32_t y = 0; y < CELL_H; y++) {
        volatile uint32_t *p = pixel_row(py + y) + px;
        uint32_t gy = y / SCALE;
        uint8_t bits = gy < 8 ? glyph[gy] : 0;
        for (uint32_t x = 0; x < CELL_W; x++) {
            /* Bit 0 is the leftmost pixel in this font. */
            p[x] = (bits >> (x / SCALE)) & 1 ? vfg : vbg;
        }
    }
}

/* Scroll the text area one line up. Copies whole scan lines. */
static void scroll(void)
{
    uint32_t text_h = rows() * CELL_H;
    uint32_t line_words = fb.width;

    for (uint32_t y = 0; y + CELL_H < text_h; y++) {
        volatile uint32_t *dst = pixel_row(text_top + y);
        volatile uint32_t *src = pixel_row(text_top + y + CELL_H);
        for (uint32_t x = 0; x < line_words; x++) {
            dst[x] = src[x];
        }
    }
    fb_fill_rect(0, text_top + text_h - CELL_H, fb.width, CELL_H, bg);
}

static void newline(void)
{
    col = 0;
    if (row + 1 < rows()) {
        row++;
    } else {
        scroll();
    }
}

static bool console_enabled = true;

void fb_console_set_enabled(bool on)
{
    console_enabled = on;
}

const struct fb_info *fb_current(void)
{
    return ready ? &fb : NULL;
}

void fb_console_putc(char c)
{
    if (!ready || !console_enabled || cols() == 0 || rows() == 0) {
        return;
    }
    switch (c) {
    case '\n':
        newline();
        return;
    case '\r':
        col = 0;
        return;
    case '\b':
        if (col > 0) {
            col--;
        }
        return;
    case '\t':
        do {
            fb_console_putc(' ');
        } while (col % 4 != 0);
        return;
    default:
        break;
    }
    if (col >= cols()) {
        newline();
    }
    draw_glyph(col, row, c);
    col++;
}

void fb_console_set_colors(uint32_t new_fg, uint32_t new_bg)
{
    fg = new_fg;
    bg = new_bg;
}

void fb_console_set_top(uint32_t top_rows)
{
    if (!ready || top_rows >= fb.height) {
        return;
    }
    text_top = top_rows;
    col = row = 0;
}

uint32_t fb_console_cols(void)
{
    return ready ? cols() : 0;
}

uint32_t fb_console_cell_height(void)
{
    return CELL_H;
}

uint32_t fb_console_scale(void)
{
    return scale;
}
