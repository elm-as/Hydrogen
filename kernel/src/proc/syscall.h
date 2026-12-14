#ifndef HYDROGEN_PROC_SYSCALL_H
#define HYDROGEN_PROC_SYSCALL_H

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/idt.h"

/* Called from syscall_entry.S. */
struct interrupt_frame *syscall_dispatch(struct interrupt_frame *frame);

/* True if [addr, addr + len) lies in user space and every page is mapped
 * for the current process with the user bit (and write bit if asked). */
bool user_range_ok(uint64_t addr, uint64_t len, bool writable);

#endif
