#include "console/font.h"

/* Public-domain glyph table, see third_party/font8x8/README.md. The header
 * defines the array itself, so it is included from this file only. */
#include <font8x8_basic.h>

const uint8_t *font8x8_glyph(char c)
{
    unsigned char u = (unsigned char)c;

    if (u < 0x20 || u > 0x7E) {
        u = '?';
    }
    return (const uint8_t *)font8x8_basic[u];
}
