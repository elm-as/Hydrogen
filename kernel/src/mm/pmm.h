#ifndef HYDROGEN_MM_PMM_H
#define HYDROGEN_MM_PMM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "boot/bootinfo.h"

#define PAGE_SIZE  4096ull
#define PAGE_SHIFT 12

/* Physical address -> kernel virtual address through the direct map. */
extern uint64_t hhdm_offset;

static inline void *phys_to_virt(uint64_t phys)
{
    return (void *)(uintptr_t)(phys + hhdm_offset);
}

static inline uint64_t virt_to_phys_hhdm(const void *virt)
{
    return (uint64_t)(uintptr_t)virt - hhdm_offset;
}

/* Bitmap allocator over the usable regions of the memory map (ADR 0007).
 * Frames below 1 MiB are never handed out. */
void pmm_init(const struct boot_info *bi);

/* One zeroed 4 KiB frame, or 0 when memory is exhausted. */
uint64_t pmm_alloc(void);
/* Free a frame from pmm_alloc. Freeing a frame twice, or one the allocator
 * does not own, panics. */
void pmm_free(uint64_t phys);

/* `count` physically contiguous zeroed frames, or 0 (used for DMA, H4). */
uint64_t pmm_alloc_contiguous(size_t count);

size_t pmm_free_frames(void);
size_t pmm_total_frames(void);
bool pmm_is_managed(uint64_t phys);

#endif
