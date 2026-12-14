/* Console line discipline (ADR 0010): echo, backspace, Enter. Bytes come
 * from the keyboard driver in interrupt context; read(0) takes whole
 * lines and blocks while none is complete. */

#include "console/tty.h"

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/serial.h"
#include "console/fb.h"
#include "proc/proc.h"

#define LINE_MAX 255
#define READY_MAX 1024

static char line[LINE_MAX];
static size_t line_len;
static char ready[READY_MAX]; /* completed lines, oldest first */
static size_t ready_len;
static struct thread *reader;

static void echo(char c)
{
    serial_putc(c);
    fb_console_putc(c);
}

void tty_input(char c)
{
    if (c == '\r' || c == '\n') {
        echo('\n');
        if (ready_len + line_len + 1 <= READY_MAX) {
            for (size_t i = 0; i < line_len; i++) {
                ready[ready_len++] = line[i];
            }
            ready[ready_len++] = '\n';
        }
        line_len = 0;
        thread_wake(reader);
        reader = NULL;
        return;
    }
    if (c == '\b' || c == 0x7F) {
        if (line_len > 0) {
            line_len--;
            echo('\b');
            echo(' ');
            echo('\b');
        }
        return;
    }
    if ((unsigned char)c < 0x20 && c != '\t') {
        return; /* other control keys are ignored for now */
    }
    if (line_len < LINE_MAX) {
        line[line_len++] = c;
        echo(c);
    }
}

int64_t tty_read(char *buf, size_t len, bool *must_block)
{
    uint64_t flags = cpu_save_flags_cli();
    *must_block = false;
    if (ready_len == 0) {
        reader = sched_current();
        *must_block = true;
        cpu_restore_flags(flags);
        return 0;
    }
    size_t n = 0;
    while (n < len && n < ready_len) {
        buf[n] = ready[n];
        n++;
        if (buf[n - 1] == '\n') {
            break;
        }
    }
    for (size_t i = n; i < ready_len; i++) {
        ready[i - n] = ready[i];
    }
    ready_len -= n;
    cpu_restore_flags(flags);
    return (int64_t)n;
}
