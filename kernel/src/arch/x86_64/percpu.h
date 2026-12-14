#ifndef HYDROGEN_ARCH_X86_64_PERCPU_H
#define HYDROGEN_ARCH_X86_64_PERCPU_H

#include <stdint.h>

/* Per-CPU block reached through GS in kernel mode. The field offsets are
 * used by syscall_entry.S and must not change. */
struct percpu {
    uint64_t kernel_rsp; /* gs:0, kernel stack top of the running thread */
    uint64_t user_rsp;   /* gs:8, scratch during syscall entry */
};

extern struct percpu percpu0;

/* Set GS base to percpu0 and program the syscall MSRs. */
void percpu_init(void);
void syscall_init(void);

#endif
