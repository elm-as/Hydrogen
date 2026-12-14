#ifndef HYDROGEN_CONSOLE_LOGO_H
#define HYDROGEN_CONSOLE_LOGO_H

#include <stddef.h>

/* "HYDROGEN" in block letters, drawn from a 5x5 bitmap per letter. */
#define LOGO_ROWS  5
#define LOGO_WIDTH 47 /* 8 letters of 5 columns, 1 column between them */

/* Write row `row` (0..LOGO_ROWS-1) of the logo into `out` (at least
 * LOGO_WIDTH + 1 bytes), NUL-terminated, with no trailing spaces. */
void logo_row(size_t row, char *out);

#endif
