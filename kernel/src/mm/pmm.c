#include "mm/pmm.h"

#include "arch/x86_64/cpu.h"
#include "console/console.h"
#include "lib/string.h"
#include "panic.h"

#define LOW_MEMORY_LIMIT 0x100000ull /* 1 MiB */

uint64_t hhdm_offset;

/* Bit set = frame in use or not allocatable. One bit per frame from
 * physical address 0 to max_frame. */
static uint8_t *bitmap;
static uint64_t max_frame;
static size_t total_frames;
static size_t free_frames;
static uint64_t next_hint;

static bool bit_test(uint64_t f) { return bitmap[f / 8] & (1u << (f % 8)); }
static void bit_set(uint64_t f) { bitmap[f / 8] |= (uint8_t)(1u << (f % 8)); }
static void bit_clear(uint64_t f) { bitmap[f / 8] &= (uint8_t)~(1u << (f % 8)); }

void pmm_init(const struct boot_info *bi)
{
    hhdm_offset = bi->hhdm_offset;

    uint64_t top = 0;
    for (size_t i = 0; i < bi->region_count; i++) {
        const struct mem_region *r = &bi->regions[i];
        if (r->type == MEM_USABLE && r->base + r->length > top) {
            top = r->base + r->length;
        }
    }
    max_frame = top / PAGE_SIZE;
    size_t bitmap_bytes = (size_t)((max_frame + 7) / 8);
    uint64_t bitmap_pages = (bitmap_bytes + PAGE_SIZE - 1) / PAGE_SIZE;

    /* Put the bitmap in the first usable region above 1 MiB that holds it. */
    uint64_t bitmap_phys = 0;
    for (size_t i = 0; i < bi->region_count && bitmap_phys == 0; i++) {
        const struct mem_region *r = &bi->regions[i];
        uint64_t base = r->base < LOW_MEMORY_LIMIT ? LOW_MEMORY_LIMIT : r->base;
        if (r->type == MEM_USABLE && base < r->base + r->length &&
            r->base + r->length - base >= bitmap_pages * PAGE_SIZE) {
            bitmap_phys = base;
        }
    }
    if (bitmap_phys == 0) {
        panic("pmm: no usable region can hold the %zu-byte frame bitmap", bitmap_bytes);
    }
    bitmap = phys_to_virt(bitmap_phys);

    /* Everything starts as used; usable frames are then released. */
    memset(bitmap, 0xFF, bitmap_bytes);
    for (size_t i = 0; i < bi->region_count; i++) {
        const struct mem_region *r = &bi->regions[i];
        if (r->type != MEM_USABLE) {
            continue;
        }
        for (uint64_t a = r->base; a < r->base + r->length; a += PAGE_SIZE) {
            if (a < LOW_MEMORY_LIMIT) {
                continue;
            }
            bit_clear(a / PAGE_SIZE);
            total_frames++;
        }
    }
    for (uint64_t p = 0; p < bitmap_pages; p++) {
        bit_set(bitmap_phys / PAGE_SIZE + p);
    }
    free_frames = total_frames - bitmap_pages;
    next_hint = LOW_MEMORY_LIMIT / PAGE_SIZE;

    kprintf("[pmm] %zu frames managed (%zu MiB), bitmap %zu bytes at %p\n",
            total_frames, total_frames / 256, bitmap_bytes, (void *)bitmap_phys);
}

static uint64_t find_run(size_t count)
{
    uint64_t run = 0;
    for (uint64_t pass = 0; pass < 2; pass++) {
        uint64_t start = pass == 0 ? next_hint : LOW_MEMORY_LIMIT / PAGE_SIZE;
        uint64_t end = pass == 0 ? max_frame : next_hint;
        run = 0;
        for (uint64_t f = start; f < end; f++) {
            run = bit_test(f) ? 0 : run + 1;
            if (run == count) {
                return f + 1 - count;
            }
        }
    }
    return 0;
}

uint64_t pmm_alloc_contiguous(size_t count)
{
    if (count == 0) {
        return 0;
    }
    uint64_t flags = cpu_save_flags_cli();
    uint64_t first = free_frames >= count ? find_run(count) : 0;
    if (first != 0) {
        for (uint64_t f = first; f < first + count; f++) {
            bit_set(f);
        }
        free_frames -= count;
        next_hint = first + count;
    }
    cpu_restore_flags(flags);

    if (first == 0) {
        return 0;
    }
    memset(phys_to_virt(first * PAGE_SIZE), 0, count * PAGE_SIZE);
    return first * PAGE_SIZE;
}

uint64_t pmm_alloc(void)
{
    return pmm_alloc_contiguous(1);
}

bool pmm_is_managed(uint64_t phys)
{
    return phys >= LOW_MEMORY_LIMIT && phys / PAGE_SIZE < max_frame;
}

void pmm_free(uint64_t phys)
{
    if ((phys & (PAGE_SIZE - 1)) != 0 || !pmm_is_managed(phys)) {
        panic("pmm_free: %p is not a frame owned by the allocator", (void *)phys);
    }
    uint64_t flags = cpu_save_flags_cli();
    uint64_t f = phys / PAGE_SIZE;
    if (!bit_test(f)) {
        cpu_restore_flags(flags);
        panic("pmm_free: double free of frame %p", (void *)phys);
    }
    bit_clear(f);
    free_frames++;
    cpu_restore_flags(flags);
}

size_t pmm_free_frames(void) { return free_frames; }
size_t pmm_total_frames(void) { return total_frames; }
