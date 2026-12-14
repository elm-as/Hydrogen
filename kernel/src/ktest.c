#include "ktest.h"

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/apic.h"
#include "console/console.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "panic.h"

#define CHECK(cond, ...)                 \
    do {                                 \
        if (!(cond)) {                   \
            panic("ktest: " __VA_ARGS__); \
        }                                \
    } while (0)

static void test_pmm(void)
{
    enum { N = 512 };
    static uint64_t frames[N];
    size_t before = pmm_free_frames();

    for (int i = 0; i < N; i++) {
        frames[i] = pmm_alloc();
        CHECK(frames[i] != 0, "pmm: allocation %d failed", i);
        CHECK(frames[i] % PAGE_SIZE == 0, "pmm: frame %p not aligned", (void *)frames[i]);
        CHECK(frames[i] >= 0x100000, "pmm: frame %p below 1 MiB", (void *)frames[i]);
        uint64_t *p = phys_to_virt(frames[i]);
        CHECK(p[0] == 0 && p[511] == 0, "pmm: frame %p not zeroed", (void *)frames[i]);
        p[0] = frames[i]; /* tag it to detect a frame handed out twice */
    }
    for (int i = 0; i < N; i++) {
        uint64_t *p = phys_to_virt(frames[i]);
        CHECK(p[0] == frames[i], "pmm: frame %p was handed out twice", (void *)frames[i]);
    }
    CHECK(pmm_free_frames() == before - N, "pmm: free count off after allocation");
    for (int i = 0; i < N; i++) {
        pmm_free(frames[i]);
    }
    CHECK(pmm_free_frames() == before, "pmm: free count not restored");

    uint64_t run = pmm_alloc_contiguous(16);
    CHECK(run != 0, "pmm: contiguous allocation failed");
    for (int i = 0; i < 16; i++) {
        pmm_free(run + (uint64_t)i * PAGE_SIZE);
    }
    kprintf("[ktest] pmm: PASS (%d frames, contiguous run)\n", N);
}

static void test_vmm(void)
{
    address_space_t ks = vmm_kernel_space();
    uint64_t va = KERNEL_HEAP_LIMIT - 16 * PAGE_SIZE; /* unused by the heap so far */
    uint64_t frame = pmm_alloc();
    uint64_t flags = 0;

    CHECK(vmm_translate(ks, va, NULL) == 0, "vmm: test address already mapped");
    CHECK(vmm_map(ks, va, frame, PTE_WRITE | PTE_NX), "vmm: map failed");
    CHECK(!vmm_map(ks, va, frame, PTE_WRITE), "vmm: double map was accepted");
    CHECK(vmm_translate(ks, va + 123, &flags) == frame + 123, "vmm: translate wrong");
    CHECK((flags & PTE_NX) && (flags & PTE_WRITE), "vmm: flags not kept");

    /* Same frame through two mappings: the new one and the direct map. */
    *(volatile uint64_t *)(uintptr_t)va = 0x1234567890abcdefull;
    CHECK(*(volatile uint64_t *)phys_to_virt(frame) == 0x1234567890abcdefull,
          "vmm: write not visible through the direct map");

    CHECK(vmm_unmap(ks, va) == frame, "vmm: unmap returned the wrong frame");
    CHECK(vmm_translate(ks, va, NULL) == 0, "vmm: page still mapped after unmap");
    pmm_free(frame);

    /* Kernel sections must carry their intended permissions. */
    extern char __text_start[], __rodata_start[], __data_start[];
    vmm_translate(ks, (uint64_t)(uintptr_t)__text_start, &flags);
    CHECK(!(flags & PTE_WRITE) && !(flags & PTE_NX), ".text must be R+X");
    vmm_translate(ks, (uint64_t)(uintptr_t)__rodata_start, &flags);
    CHECK(!(flags & PTE_WRITE) && (flags & PTE_NX), ".rodata must be R, NX");
    vmm_translate(ks, (uint64_t)(uintptr_t)__data_start, &flags);
    CHECK((flags & PTE_WRITE) && (flags & PTE_NX), ".data must be RW, NX");
    CHECK(vmm_translate(ks, 0, NULL) == 0, "page 0 must not be mapped");

    kprintf("[ktest] vmm: PASS (map/translate/unmap, section permissions)\n");
}

static void test_heap(void)
{
    enum { N = 200 };
    static uint8_t *ptrs[N];
    size_t used_before = heap_used_bytes();

    for (int i = 0; i < N; i++) {
        size_t size = 1 + (size_t)(i * 37) % 3000;
        ptrs[i] = kmalloc(size);
        CHECK(ptrs[i] != NULL, "heap: kmalloc(%zu) failed", size);
        CHECK((uintptr_t)ptrs[i] % 16 == 0, "heap: block not 16-byte aligned");
        memset(ptrs[i], (uint8_t)i, size);
    }
    for (int i = 0; i < N; i++) {
        size_t size = 1 + (size_t)(i * 37) % 3000;
        for (size_t j = 0; j < size; j++) {
            CHECK(ptrs[i][j] == (uint8_t)i, "heap: block %d overwritten (overlap)", i);
        }
    }
    /* Free in an interleaved order to exercise merging in both directions. */
    for (int i = 0; i < N; i += 2) {
        kfree(ptrs[i]);
    }
    heap_check();
    for (int i = 1; i < N; i += 2) {
        kfree(ptrs[i]);
    }
    heap_check();
    CHECK(heap_used_bytes() == used_before, "heap: leak, %zu bytes still used",
          heap_used_bytes() - used_before);

    /* After merging, one large block must fit where the small ones were. */
    void *big = kmalloc(256 * 1024);
    CHECK(big != NULL, "heap: 256 KiB allocation failed");
    memset(big, 0xAB, 256 * 1024);
    kfree(big);
    CHECK(kmalloc(0) == NULL, "heap: kmalloc(0) must return NULL");
    kfree(NULL);
    heap_check();
    kprintf("[ktest] heap: PASS (%d blocks, merge, 256 KiB block)\n", N);
}

void ktest_memory(void)
{
    test_pmm();
    test_vmm();
    test_heap();
}

void ktest_timer(void)
{
    uint64_t start = timer_ticks();
    timer_sleep_ms(200);
    uint64_t elapsed = timer_ticks() - start;
    CHECK(elapsed >= 20 && elapsed <= 40, "timer: 200 ms sleep took %llu ticks",
          (unsigned long long)elapsed);
    kprintf("[ktest] timer: PASS (200 ms = %llu ticks at %d Hz)\n",
            (unsigned long long)elapsed, TIMER_HZ);
}
