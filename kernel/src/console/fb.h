#ifndef HYDROGEN_CONSOLE_FB_H
#define HYDROGEN_CONSOLE_FB_H

#include <stdbool.h>
#include <stdint.h>

/* Linear framebuffer description, already validated (see boot/bootinfo.c).
 * Only 32 bits per pixel, direct RGB, is supported for now. */
struct fb_info {
    volatile uint8_t *base;
    uint32_t width;
    uint32_t height;
    uint32_t pitch; /* bytes per scan line */
    uint8_t red_shift, green_shift, blue_shift;
};

/* 0xRRGGBB colors. */
#define FB_COLOR_BG     0x101820u
#define FB_COLOR_FG     0xE6E6E6u
#define FB_COLOR_ACCENT 0x00A0E0u /* banner bar; checked by tools/test-fb.sh */
#define FB_COLOR_ERROR  0xC0392Bu

void fb_init(const struct fb_info *info);
bool fb_ready(void);
void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb);

/* Text console on top of the framebuffer: 8x8 glyphs at 2x scale on screens
 * of 1024x600 or more, 1x below. Lines longer than the screen wrap to the
 * next line and the text area scrolls when full. */
void fb_console_putc(char c);
void fb_console_set_colors(uint32_t fg, uint32_t bg);
/* Reserve `rows` pixel rows at the top of the screen (not scrolled). */
void fb_console_set_top(uint32_t rows);

/* Text columns that fit the screen width, height of a text line in pixels,
 * and the glyph scale in use (all depend on the framebuffer size). */
uint32_t fb_console_cols(void);
uint32_t fb_console_cell_height(void);
uint32_t fb_console_scale(void);

/* While a user program owns the screen (ADR 0011) the console draws
 * nothing; kernel messages still go to serial. */
void fb_console_set_enabled(bool on);
const struct fb_info *fb_current(void);

#endif
