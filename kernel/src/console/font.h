#ifndef HYDROGEN_CONSOLE_FONT_H
#define HYDROGEN_CONSOLE_FONT_H

#include <stdint.h>

/* 8 bytes per glyph, one per row, bit 0 = leftmost pixel.
 * Characters outside printable ASCII are drawn as '?'. */
const uint8_t *font8x8_glyph(char c);

#endif
