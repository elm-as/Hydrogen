#ifndef HYDROGEN_CONSOLE_TTY_H
#define HYDROGEN_CONSOLE_TTY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Feed one input byte (interrupt context, interrupts off). */
void tty_input(char c);

/* Copy at most one complete line (with its '\n') into the kernel buffer
 * `buf`. Sets *must_block when no line is ready yet; the caller blocks
 * and retries, and the next Enter wakes it. */
int64_t tty_read(char *buf, size_t len, bool *must_block);

#endif
