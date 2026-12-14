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

/* Text console on top of the framebuffer, 8x8 glyphs drawn at 2x scale. */
void fb_console_putc(char c);
void fb_console_set_colors(uint32_t fg, uint32_t bg);
/* Reserve `rows` pixel rows at the top of the screen (not scrolled). */
void fb_console_set_top(uint32_t rows);

#endif
