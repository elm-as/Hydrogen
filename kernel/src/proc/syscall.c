/* System call dispatch (ADR 0008). Runs with interrupts disabled (SFMASK
 * clears IF), on the calling thread's kernel stack. */

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/apic.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/serial.h"
#include "console/fb.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/proc.h"
#include "proc/syscall.h"

#include <hydrogen/syscall.h>

#define WRITE_MAX (64 * 1024)

bool user_range_ok(uint64_t addr, uint64_t len, bool writable)
{
    if (len == 0) {
        return true;
    }
    uint64_t end = addr + len;
    if (end < addr || end > USER_SPACE_TOP) {
        return false;
    }
    address_space_t as = sched_current()->process->space;
    for (uint64_t page = addr & ~(PAGE_SIZE - 1); page < end; page += PAGE_SIZE) {
        uint64_t flags = 0;
        if (vmm_translate(as, page, &flags) == 0 || !(flags & PTE_USER) ||
            (writable && !(flags & PTE_WRITE))) {
            return false;
        }
    }
    return true;
}

static int64_t sys_write(uint64_t fd, uint64_t buf, uint64_t len)
{
    if (fd != 1 && fd != 2) {
        return -HY_EBADF;
    }
    if (len > WRITE_MAX) {
        len = WRITE_MAX;
    }
    if (!user_range_ok(buf, len, false)) {
        return -HY_EFAULT;
    }
    const char *p = (const char *)(uintptr_t)buf;
    for (uint64_t i = 0; i < len; i++) {
        serial_putc(p[i]);
        fb_console_putc(p[i]);
    }
    return (int64_t)len;
}

struct interrupt_frame *syscall_dispatch(struct interrupt_frame *f)
{
    struct thread *t = sched_current();
    uint64_t a0 = f->rdi, a1 = f->rsi, a2 = f->rdx;
    int64_t ret;

    switch (f->rax) {
    case HY_SYS_ABI_VERSION:
        ret = HY_ABI_VERSION;
        break;
    case HY_SYS_EXIT:
        return process_exit_current(f, (int)a0);
    case HY_SYS_WRITE:
        ret = sys_write(a0, a1, a2);
        break;
    case HY_SYS_YIELD:
        f->rax = 0;
        return sched_switch(f);
    case HY_SYS_GETPID:
        ret = t->process->pid;
        break;
    case HY_SYS_SLEEP_MS:
        f->rax = 0;
        t->wake_tick = timer_ticks() + (a0 * TIMER_HZ + 999) / 1000;
        t->state = THREAD_SLEEPING;
        return sched_switch(f);
    default:
        ret = -HY_ENOSYS;
        break;
    }
    f->rax = (uint64_t)ret;
    return f;
}
