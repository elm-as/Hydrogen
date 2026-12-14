#include "mm/heap.h"

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/cpu.h"
#include "lib/string.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "panic.h"

/* Blocks are laid out back to back from KERNEL_HEAP_BASE to heap_end.
 * Each starts with this 32-byte header; the payload follows, 16-byte
 * aligned. Adjacent free blocks are merged on free. */
struct block {
    uint32_t magic;
    uint32_t free;
    uint64_t size;        /* payload bytes, multiple of 16 */
    struct block *prev;   /* previous block in address order, or NULL */
    uint64_t reserved;
};

#define MAGIC_USED 0x48594452u /* "HYDR" */
#define MAGIC_FREE 0x46524545u /* "FREE" */
#define ALIGN      16u
#define MIN_SPLIT  (sizeof(struct block) + ALIGN)

_Static_assert(sizeof(struct block) % ALIGN == 0, "header keeps payload aligned");

static struct block *first;
static uint64_t heap_end;
static size_t used_bytes;

static struct block *next_of(struct block *b)
{
    uint64_t n = (uint64_t)(uintptr_t)b + sizeof *b + b->size;
    return n < heap_end ? (struct block *)(uintptr_t)n : NULL;
}

static size_t held_frames; /* frames grow() took, page tables included */

static bool grow(uint64_t min_bytes)
{
    uint64_t bytes = (min_bytes + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (bytes < 16 * PAGE_SIZE) {
        bytes = 16 * PAGE_SIZE;
    }
    if (heap_end + bytes > KERNEL_HEAP_LIMIT) {
        return false;
    }
    size_t free_before = pmm_free_frames();
    for (uint64_t off = 0; off < bytes; off += PAGE_SIZE) {
        uint64_t frame = pmm_alloc();
        if (frame == 0 || !vmm_map(vmm_kernel_space(), heap_end + off, frame,
                                   PTE_WRITE | PTE_NX)) {
            held_frames += free_before - pmm_free_frames();
            return false; /* pages mapped so far stay part of the heap */
        }
    }
    held_frames += free_before - pmm_free_frames(); /* pages and page tables */

    /* Turn the new space into a free block, merged with a free last block. */
    struct block *last = first;
    while (last != NULL && next_of(last) != NULL) {
        last = next_of(last);
    }
    if (last != NULL && last->free) {
        last->size += bytes;
    } else {
        struct block *b = (struct block *)(uintptr_t)heap_end;
        *b = (struct block){ MAGIC_FREE, 1, bytes - sizeof *b, last, 0 };
        if (first == NULL) {
            first = b;
        }
    }
    heap_end += bytes;
    return true;
}

void heap_init(void)
{
    heap_end = KERNEL_HEAP_BASE;
    first = NULL;
    if (!grow(PAGE_SIZE)) {
        panic("heap: cannot map the initial heap pages");
    }
}

static void check_block(struct block *b)
{
    if ((b->magic != MAGIC_USED && b->magic != MAGIC_FREE) ||
        (b->magic == MAGIC_FREE) != (b->free != 0) || b->size % ALIGN != 0) {
        panic("heap: corrupted block header at %p", (void *)b);
    }
}

static void split(struct block *b, uint64_t size)
{
    if (b->size < size + MIN_SPLIT) {
        return;
    }
    struct block *rest = (struct block *)((uintptr_t)b + sizeof *b + size);
    *rest = (struct block){ MAGIC_FREE, 1, b->size - size - sizeof *b, b, 0 };
    b->size = size;
    struct block *after = next_of(rest);
    if (after != NULL) {
        after->prev = rest;
    }
}

void *kmalloc(size_t size)
{
    if (size == 0 || size > KERNEL_HEAP_LIMIT - KERNEL_HEAP_BASE) {
        return NULL;
    }
    uint64_t need = (size + ALIGN - 1) & ~(uint64_t)(ALIGN - 1);
    uint64_t flags = cpu_save_flags_cli();

    for (int attempt = 0; attempt < 2; attempt++) {
        for (struct block *b = first; b != NULL; b = next_of(b)) {
            check_block(b);
            if (b->free && b->size >= need) {
                split(b, need);
                b->free = 0;
                b->magic = MAGIC_USED;
                used_bytes += b->size;
                cpu_restore_flags(flags);
                return (void *)(b + 1);
            }
        }
        if (attempt == 0 && !grow(need + sizeof(struct block))) {
            break;
        }
    }
    cpu_restore_flags(flags);
    return NULL;
}

void *kzalloc(size_t size)
{
    void *p = kmalloc(size);
    if (p != NULL) {
        memset(p, 0, size);
    }
    return p;
}

static void merge_with_next(struct block *b)
{
    struct block *n = next_of(b);
    if (n != NULL && n->free) {
        b->size += sizeof *n + n->size;
        n->magic = 0;
        struct block *after = next_of(b);
        if (after != NULL) {
            after->prev = b;
        }
    }
}

void kfree(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
    uint64_t addr = (uint64_t)(uintptr_t)ptr;
    if (addr < KERNEL_HEAP_BASE + sizeof(struct block) || addr >= heap_end ||
        addr % ALIGN != 0) {
        panic("kfree: %p is not a heap pointer", ptr);
    }
    struct block *b = (struct block *)ptr - 1;
    if (b->magic == MAGIC_FREE) {
        panic("kfree: double free of %p", ptr);
    }
    if (b->magic != MAGIC_USED) {
        panic("kfree: %p has no valid block header (corruption or bad pointer)", ptr);
    }

    uint64_t flags = cpu_save_flags_cli();
    used_bytes -= b->size;
    b->free = 1;
    b->magic = MAGIC_FREE;
    merge_with_next(b);
    if (b->prev != NULL && b->prev->free) {
        merge_with_next(b->prev);
    }
    cpu_restore_flags(flags);
}

size_t heap_used_bytes(void)
{
    return used_bytes;
}

size_t heap_pages(void)
{
    return held_frames;
}

void heap_check(void)
{
    uint64_t flags = cpu_save_flags_cli();
    struct block *prev = NULL;
    for (struct block *b = first; b != NULL; b = next_of(b)) {
        check_block(b);
        if (b->prev != prev) {
            panic("heap: broken prev link at %p", (void *)b);
        }
        if (prev != NULL && prev->free && b->free) {
            panic("heap: adjacent free blocks were not merged at %p", (void *)b);
        }
        prev = b;
    }
    cpu_restore_flags(flags);
}
