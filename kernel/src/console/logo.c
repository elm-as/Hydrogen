#include "console/logo.h"

#include <stdint.h>

/* One bitmap row per byte, bit 4 is the leftmost column. */
static const uint8_t letters[8][LOGO_ROWS] = {
    { 0x11, 0x11, 0x1F, 0x11, 0x11 }, /* H */
    { 0x11, 0x0A, 0x04, 0x04, 0x04 }, /* Y */
    { 0x1E, 0x11, 0x11, 0x11, 0x1E }, /* D */
    { 0x1E, 0x11, 0x1E, 0x14, 0x12 }, /* R */
    { 0x0E, 0x11, 0x11, 0x11, 0x0E }, /* O */
    { 0x0F, 0x10, 0x17, 0x11, 0x0F }, /* G */
    { 0x1F, 0x10, 0x1E, 0x10, 0x1F }, /* E */
    { 0x11, 0x19, 0x15, 0x13, 0x11 }, /* N */
};

void logo_row(size_t row, char *out)
{
    size_t n = 0;
    size_t last = 0;
    for (size_t l = 0; l < 8; l++) {
        for (int bit = 4; bit >= 0; bit--) {
            char c = (letters[l][row] >> bit) & 1 ? '#' : ' ';
            out[n++] = c;
            if (c != ' ') {
                last = n;
            }
        }
        if (l != 7) {
            out[n++] = ' ';
        }
    }
    out[last] = '\0';
}
