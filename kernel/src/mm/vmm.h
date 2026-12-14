#ifndef HYDROGEN_MM_VMM_H
#define HYDROGEN_MM_VMM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "boot/bootinfo.h"

/* Page table entry flags (x86-64, 4-level paging). */
#define PTE_PRESENT  (1ull << 0)
#define PTE_WRITE    (1ull << 1)
#define PTE_USER     (1ull << 2)
#define PTE_PWT      (1ull << 3)
#define PTE_PCD      (1ull << 4)
#define PTE_SHARED   (1ull << 9)  /* OS bit: frame owned elsewhere (shm, framebuffer) */
#define PTE_NX       (1ull << 63)
#define PTE_ADDR_MASK 0x000FFFFFFFFFF000ull

/* Virtual layout, ADR 0007. */
#define KERNEL_HEAP_BASE   0xffffc00000000000ull
#define KERNEL_HEAP_LIMIT  0xffffc10000000000ull
#define KERNEL_STACK_BASE  0xffffd00000000000ull
#define KERNEL_STACK_LIMIT 0xffffd10000000000ull
#define MMIO_BASE          0xffffe00000000000ull
#define MMIO_LIMIT         0xffffe10000000000ull
#define USER_SPACE_TOP     0x0000800000000000ull

/* An address space is identified by the physical address of its PML4. */
typedef uint64_t address_space_t;

/* Build the kernel's page tables from the memory map and switch to them. */
void vmm_init(const struct boot_info *bi);

address_space_t vmm_kernel_space(void);

/* Map one 4 KiB page. Returns false if out of memory or already mapped. */
bool vmm_map(address_space_t as, uint64_t va, uint64_t pa, uint64_t flags);
/* Unmap one page; returns the physical address it mapped, or 0. */
uint64_t vmm_unmap(address_space_t as, uint64_t va);
/* Physical address mapped at va, or 0 if unmapped. *flags gets the PTE flags. */
uint64_t vmm_translate(address_space_t as, uint64_t va, uint64_t *flags);

/* Map a physical MMIO range uncached; returns its kernel virtual address. */
void *vmm_map_mmio(uint64_t phys, size_t size);

/* Allocate a kernel stack of `pages` pages with an unmapped guard page below
 * it. Returns the top of the stack (initial rsp), or 0. */
uint64_t vmm_alloc_kernel_stack(size_t pages);

/* Unmap and free a stack from vmm_alloc_kernel_stack. Its virtual range
 * is kept for the next stack of the same size; until then a stale pointer
 * into it faults. */
void vmm_free_kernel_stack(uint64_t top, size_t pages);

/* New user address space sharing the kernel half (H3). */
address_space_t vmm_create_user_space(void);
/* Free a user address space: every user page, page table and the PML4. */
void vmm_destroy_user_space(address_space_t as);
void vmm_switch(address_space_t as);

#endif
