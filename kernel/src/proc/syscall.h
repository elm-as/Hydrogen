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

/* Give the screen back to the text console if `pid` owns it. */
void fb_release_owner(int pid);

/* User addresses where shared memory and the framebuffer are mapped. */
#define USER_MMAP_BASE 0x0000600000000000ull
#define USER_FB_BASE   0x0000500000000000ull

#endif
