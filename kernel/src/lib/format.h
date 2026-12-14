#ifndef HYDROGEN_LIB_FORMAT_H
#define HYDROGEN_LIB_FORMAT_H

#include <stdarg.h>
#include <stddef.h>

/* Minimal printf engine. Each output character goes to `emit(c, ctx)`.
 *
 * Supported: %% %c %s %d %i %u %x %X %p, the length modifiers l, ll and z,
 * a field width, the '0' and '-' flags. %p prints 0x and 16 hex digits.
 * Anything else is printed literally, so a bad format is visible instead of
 * silently consuming arguments. Returns the number of characters emitted. */
typedef void (*format_emit_fn)(char c, void *ctx);

size_t format_v(format_emit_fn emit, void *ctx, const char *fmt, va_list ap);

/* Format into buf (always NUL-terminated when size > 0). Returns the length
 * the full output would have had, like snprintf. */
size_t format_buf(char *buf, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif
