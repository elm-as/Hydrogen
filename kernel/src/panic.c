#include "panic.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/serial.h"
#include "console/console.h"
#include "console/fb.h"
#include "lib/format.h"

extern char __kernel_start[], __kernel_end[];

static bool in_panic;

static void emit(char c, void *ctx)
{
    (void)ctx;
    serial_putc(c);
    fb_console_putc(c);
}

/* Walk the rbp chain (the kernel is built with -fno-omit-frame-pointer).
 * Stops on anything that does not look like a kernel stack frame. */
static void backtrace(void)
{
    uintptr_t *frame = __builtin_frame_address(0);

    kputs("backtrace:\n");
    for (int depth = 0; depth < 16 && frame != NULL; depth++) {
        uintptr_t rip = frame[1];
        if (rip < (uintptr_t)__kernel_start || rip >= (uintptr_t)__kernel_end) {
            break;
        }
        kprintf("  #%d %p\n", depth, (void *)rip);
        uintptr_t *next = (uintptr_t *)frame[0];
        if (next <= frame || ((uintptr_t)next & 7) != 0) {
            break;
        }
        frame = next;
    }
}

void panic_at(const char *file, int line, const char *fmt, ...)
{
    va_list ap;

    __asm__ volatile("cli");

    if (in_panic) {
        /* Panic while panicking: print the bare minimum and stop. */
        serial_write("\nHYDROGEN_PANIC (nested)\n");
        cpu_halt_forever();
    }
    in_panic = true;

    fb_console_set_colors(FB_COLOR_FG, FB_COLOR_ERROR);
    kputs("\n*** HYDROGEN_PANIC: ");
    va_start(ap, fmt);
    format_v(emit, NULL, fmt, ap);
    va_end(ap);
    kprintf("\n*** at %s:%d\n", file, line);
    backtrace();
    kputs("*** system halted\n");

    cpu_halt_forever();
}
