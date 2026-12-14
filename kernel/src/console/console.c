#include "console/console.h"

#include <stdarg.h>

#include "arch/x86_64/serial.h"
#include "console/fb.h"
#include "lib/format.h"

static void emit(char c, void *ctx)
{
    (void)ctx;
    serial_putc(c);
    fb_console_putc(c);
}

void kputs(const char *s)
{
    while (*s != '\0') {
        emit(*s++, NULL);
    }
}

void kprintf(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    format_v(emit, NULL, fmt, ap);
    va_end(ap);
}
