#include "console/console.h"

#include <stdarg.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/serial.h"
#include "console/fb.h"
#include "lib/format.h"

static void emit(char c, void *ctx)
{
    (void)ctx;
    serial_putc(c);
    fb_console_putc(c);
}

/* Output is done with interrupts off so a message is never split by a
 * context switch (user writes would land in the middle of it). */
void kputs(const char *s)
{
    uint64_t flags = cpu_save_flags_cli();
    while (*s != '\0') {
        emit(*s++, NULL);
    }
    cpu_restore_flags(flags);
}

void kprintf(const char *fmt, ...)
{
    va_list ap;

    uint64_t flags = cpu_save_flags_cli();
    va_start(ap, fmt);
    format_v(emit, NULL, fmt, ap);
    va_end(ap);
    cpu_restore_flags(flags);
}

static void emit_serial(char c, void *ctx)
{
    (void)ctx;
    serial_putc(c);
}

/* Diagnostics that would clutter the screen (process lifecycle): serial
 * log only. */
void klog(const char *fmt, ...)
{
    va_list ap;
    uint64_t flags = cpu_save_flags_cli();
    va_start(ap, fmt);
    format_v(emit_serial, NULL, fmt, ap);
    va_end(ap);
    cpu_restore_flags(flags);
}
