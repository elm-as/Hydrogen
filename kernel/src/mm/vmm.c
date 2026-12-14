#include "mm/vmm.h"

#include "arch/x86_64/cpu.h"
#include "console/console.h"
#include "lib/string.h"
#include "mm/pmm.h"
#include "panic.h"

extern char __kernel_start[], __text_start[], __text_end[];
extern char __rodata_start[], __rodata_end[], __data_start[], __data_end[];

static address_space_t kernel_pml4;
static uint64_t kernel_phys_base;
static uint64_t kernel_virt_base;
static uint64_t mmio_next = MMIO_BASE;
static uint64_t stack_next = KERNEL_STACK_BASE;

static uint64_t *table(uint64_t phys)
{
    return phys_to_virt(phys);
}

static unsigned index_of(uint64_t va, int level)
{
    return (va >> (12 + 9 * level)) & 0x1FF;
}

/* Walk to the PTE for va. With `create`, missing tables are allocated.
 * Intermediate entries get USER when the address is in user space, so that
 * the leaf PTE alone decides user access. */
static uint64_t *walk(address_space_t as, uint64_t va, bool create)
{
    uint64_t *t = table(as);
    bool user = va < USER_SPACE_TOP;

    for (int level = 3; level > 0; level--) {
        uint64_t *e = &t[index_of(va, level)];
        if (!(*e & PTE_PRESENT)) {
            if (!create) {
                return NULL;
            }
            uint64_t frame = pmm_alloc();
            if (frame == 0) {
                return NULL;
            }
            *e = frame | PTE_PRESENT | PTE_WRITE | (user ? PTE_USER : 0);
        }
        t = table(*e & PTE_ADDR_MASK);
    }
    return &t[index_of(va, 0)];
}

bool vmm_map(address_space_t as, uint64_t va, uint64_t pa, uint64_t flags)
{
    ASSERT((va & (PAGE_SIZE - 1)) == 0 && (pa & (PAGE_SIZE - 1)) == 0);
    uint64_t *pte = walk(as, va, true);
    if (pte == NULL || (*pte & PTE_PRESENT)) {
        return false;
    }
    *pte = pa | flags | PTE_PRESENT;
    return true;
}

uint64_t vmm_unmap(address_space_t as, uint64_t va)
{
    uint64_t *pte = walk(as, va, false);
    if (pte == NULL || !(*pte & PTE_PRESENT)) {
        return 0;
    }
    uint64_t pa = *pte & PTE_ADDR_MASK;
    *pte = 0;
    if (as == read_cr3()) {
        invlpg(va);
    }
    return pa;
}

uint64_t vmm_translate(address_space_t as, uint64_t va, uint64_t *flags)
{
    uint64_t *pte = walk(as, va & ~(PAGE_SIZE - 1), false);
    if (pte == NULL || !(*pte & PTE_PRESENT)) {
        return 0;
    }
    if (flags != NULL) {
        *flags = *pte & ~PTE_ADDR_MASK;
    }
    return (*pte & PTE_ADDR_MASK) | (va & (PAGE_SIZE - 1));
}

static void map_range_or_panic(uint64_t va, uint64_t pa, uint64_t size, uint64_t flags)
{
    for (uint64_t off = 0; off < size; off += PAGE_SIZE) {
        if (!vmm_map(kernel_pml4, va + off, pa + off, flags)) {
            panic("vmm: cannot map %p -> %p", (void *)(va + off), (void *)(pa + off));
        }
    }
}

static void map_kernel_section(char *start, char *end, uint64_t flags)
{
    uint64_t va = (uint64_t)(uintptr_t)start;
    uint64_t size = (uint64_t)(uintptr_t)end - va;
    map_range_or_panic(va, kernel_phys_base + (va - kernel_virt_base), size, flags);
}

void vmm_init(const struct boot_info *bi)
{
    kernel_phys_base = bi->kernel_phys_base;
    kernel_virt_base = bi->kernel_virt_base;

    /* NX must be on before any PTE uses bit 63; WP makes read-only pages
     * read-only for the kernel too. */
    wrmsr(MSR_EFER, rdmsr(MSR_EFER) | EFER_NXE);
    write_cr0(read_cr0() | CR0_WP);

    kernel_pml4 = pmm_alloc();
    if (kernel_pml4 == 0) {
        panic("vmm: out of memory for the kernel PML4");
    }

    /* Pre-create every upper-half PML4 entry so that all address spaces
     * created later share them by copying the top 256 entries once. */
    uint64_t *pml4 = table(kernel_pml4);
    for (unsigned i = 256; i < 512; i++) {
        uint64_t frame = pmm_alloc();
        if (frame == 0) {
            panic("vmm: out of memory for kernel page tables");
        }
        pml4[i] = frame | PTE_PRESENT | PTE_WRITE;
    }

    /* Kernel image, section by section. */
    map_kernel_section(__kernel_start, __text_start, PTE_WRITE | PTE_NX); /* Limine requests */
    map_kernel_section(__text_start, __text_end, 0);
    map_kernel_section(__rodata_start, __rodata_end, PTE_NX);
    map_kernel_section(__data_start, __data_end, PTE_WRITE | PTE_NX);

    /* Direct map of every memory-map region that holds RAM or firmware
     * data. Holes and plain "reserved" ranges stay unmapped. */
    for (size_t i = 0; i < bi->region_count; i++) {
        const struct mem_region *r = &bi->regions[i];
        if (r->type == MEM_RESERVED || r->type == MEM_BAD) {
            continue;
        }
        uint64_t start = r->base & ~(PAGE_SIZE - 1);
        uint64_t end = (r->base + r->length + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        uint64_t flags = PTE_WRITE | PTE_NX;
        for (uint64_t pa = start; pa < end; pa += PAGE_SIZE) {
            uint64_t *pte = walk(kernel_pml4, pa + hhdm_offset, true);
            if (pte == NULL) {
                panic("vmm: out of memory while building the direct map");
            }
            /* Regions may share a page at their edges. */
            if (!(*pte & PTE_PRESENT)) {
                *pte = pa | flags | PTE_PRESENT;
            }
        }
    }

    write_cr3(kernel_pml4);
    kprintf("[vmm] kernel page tables active, PML4 at %p, NX and WP on\n",
            (void *)kernel_pml4);
}

address_space_t vmm_kernel_space(void)
{
    return kernel_pml4;
}

void *vmm_map_mmio(uint64_t phys, size_t size)
{
    uint64_t base = phys & ~(PAGE_SIZE - 1);
    uint64_t end = (phys + size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    uint64_t va = mmio_next;

    if (va + (end - base) > MMIO_LIMIT) {
        panic("vmm: MMIO window exhausted");
    }
    map_range_or_panic(va, base, end - base, PTE_WRITE | PTE_NX | PTE_PCD | PTE_PWT);
    mmio_next += end - base;
    return (void *)(uintptr_t)(va + (phys - base));
}

/* Freed stack ranges, reused by later stacks of the same size so that
 * creating and destroying threads does not grow the page tables. */
#define STACK_SLOTS 64
static struct {
    uint64_t top;
    size_t pages;
} free_stacks[STACK_SLOTS];
static size_t free_stack_count;

uint64_t vmm_alloc_kernel_stack(size_t pages)
{
    uint64_t flags = cpu_save_flags_cli();
    uint64_t top = 0;
    for (size_t i = 0; i < free_stack_count; i++) {
        if (free_stacks[i].pages == pages) {
            top = free_stacks[i].top;
            free_stacks[i] = free_stacks[--free_stack_count];
            break;
        }
    }
    if (top == 0) {
        uint64_t bottom = stack_next + PAGE_SIZE; /* guard page below */
        stack_next = bottom + pages * PAGE_SIZE;
        top = stack_next;
        if (stack_next > KERNEL_STACK_LIMIT) {
            cpu_restore_flags(flags);
            return 0;
        }
    }
    cpu_restore_flags(flags);

    uint64_t bottom = top - pages * PAGE_SIZE;
    for (size_t i = 0; i < pages; i++) {
        uint64_t frame = pmm_alloc();
        if (frame == 0 || !vmm_map(kernel_pml4, bottom + i * PAGE_SIZE, frame,
                                   PTE_WRITE | PTE_NX)) {
            return 0;
        }
    }
    return top;
}

void vmm_free_kernel_stack(uint64_t top, size_t pages)
{
    for (size_t i = 1; i <= pages; i++) {
        uint64_t pa = vmm_unmap(kernel_pml4, top - i * PAGE_SIZE);
        if (pa != 0) {
            pmm_free(pa);
        }
    }
    uint64_t flags = cpu_save_flags_cli();
    if (free_stack_count < STACK_SLOTS) {
        free_stacks[free_stack_count].top = top;
        free_stacks[free_stack_count].pages = pages;
        free_stack_count++;
    }
    cpu_restore_flags(flags);
}

address_space_t vmm_create_user_space(void)
{
    uint64_t pml4 = pmm_alloc();
    if (pml4 == 0) {
        return 0;
    }
    uint64_t *dst = table(pml4);
    uint64_t *src = table(kernel_pml4);
    for (unsigned i = 256; i < 512; i++) {
        dst[i] = src[i];
    }
    return pml4;
}

static void free_level(uint64_t phys, int level)
{
    uint64_t *t = table(phys);
    for (unsigned i = 0; i < 512; i++) {
        if (!(t[i] & PTE_PRESENT)) {
            continue;
        }
        uint64_t child = t[i] & PTE_ADDR_MASK;
        if (level > 0) {
            free_level(child, level - 1);
        } else if (!(t[i] & PTE_SHARED) && pmm_is_managed(child)) {
            pmm_free(child);
        }
    }
    pmm_free(phys);
}

void vmm_destroy_user_space(address_space_t as)
{
    ASSERT(as != kernel_pml4);
    ASSERT(read_cr3() != as);
    uint64_t *pml4 = table(as);
    for (unsigned i = 0; i < 256; i++) {
        if (pml4[i] & PTE_PRESENT) {
            free_level(pml4[i] & PTE_ADDR_MASK, 2);
        }
    }
    pmm_free(as);
}

void vmm_switch(address_space_t as)
{
    if (read_cr3() != as) {
        write_cr3(as);
    }
}
