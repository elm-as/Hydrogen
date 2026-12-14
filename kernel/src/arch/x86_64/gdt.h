#ifndef HYDROGEN_ARCH_X86_64_GDT_H
#define HYDROGEN_ARCH_X86_64_GDT_H

#include <stdint.h>

/* Selector layout. The order of the user entries is fixed by SYSRET, which
 * loads SS from STAR[63:48] + 8 and CS from STAR[63:48] + 16 (see H3). */
#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_USER_DATA   (0x18 | 3)
#define GDT_USER_CODE   (0x20 | 3)
#define GDT_TSS         0x28

/* IST slot used by the double-fault handler: a known-good stack even when
 * the fault came from a kernel stack overflow. */
#define IST_DOUBLE_FAULT 1

void gdt_init(void);

/* Stack loaded on a privilege change from ring 3 (H3). */
void tss_set_kernel_stack(uint64_t rsp0);

#endif
