#include "arch/x86_64/percpu.h"

#include <stddef.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/gdt.h"

#define MSR_GS_BASE 0xC0000101u

#define RFLAGS_TF 0x100u
#define RFLAGS_IF 0x200u
#define RFLAGS_DF 0x400u

_Static_assert(offsetof(struct percpu, kernel_rsp) == 0, "used by syscall_entry.S");
_Static_assert(offsetof(struct percpu, user_rsp) == 8, "used by syscall_entry.S");

struct percpu percpu0;

extern char syscall_entry[];

void percpu_init(void)
{
    /* In the kernel GS points at the per-CPU block; while user code runs
     * the two bases are swapped (swapgs on every ring change). */
    wrmsr(MSR_GS_BASE, (uint64_t)(uintptr_t)&percpu0);
    wrmsr(MSR_KERNEL_GS, 0);
}

void syscall_init(void)
{
    wrmsr(MSR_EFER, rdmsr(MSR_EFER) | EFER_SCE);
    /* STAR[47:32]: kernel CS (SS = CS + 8). STAR[63:48]: base for SYSRET,
     * which would load SS = base + 8 and CS = base + 16. Hydrogen returns
     * with iretq, but the value is kept consistent with the GDT. */
    wrmsr(MSR_STAR, ((uint64_t)GDT_KERNEL_CODE << 32) | ((uint64_t)(GDT_KERNEL_DATA | 3) << 48));
    wrmsr(MSR_LSTAR, (uint64_t)(uintptr_t)syscall_entry);
    wrmsr(MSR_SFMASK, RFLAGS_IF | RFLAGS_DF | RFLAGS_TF);
}
