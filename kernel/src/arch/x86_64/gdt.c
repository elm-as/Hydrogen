#include "arch/x86_64/gdt.h"

#include <stddef.h>

struct __attribute__((packed)) tss {
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
};

struct __attribute__((packed)) gdt_pointer {
    uint16_t limit;
    uint64_t base;
};

/* Access byte bits. */
#define A_PRESENT  0x80
#define A_DPL3     0x60
#define A_SEGMENT  0x10 /* code/data, not system */
#define A_CODE     0x08
#define A_RW       0x02
#define A_TSS64    0x09 /* available 64-bit TSS */
/* Flags nibble: L (64-bit code). */
#define F_LONG     0x2

static uint64_t gdt[7];
static struct tss tss;
static uint8_t df_stack[16384] __attribute__((aligned(16)));

static uint64_t segment(uint8_t access, uint8_t flags)
{
    /* Base and limit are ignored in long mode for code/data segments. */
    return ((uint64_t)access << 40) | ((uint64_t)flags << 52);
}

void gdt_init(void)
{
    gdt[0] = 0;
    gdt[1] = segment(A_PRESENT | A_SEGMENT | A_CODE | A_RW, F_LONG);         /* 0x08 */
    gdt[2] = segment(A_PRESENT | A_SEGMENT | A_RW, 0);                       /* 0x10 */
    gdt[3] = segment(A_PRESENT | A_DPL3 | A_SEGMENT | A_RW, 0);              /* 0x18 */
    gdt[4] = segment(A_PRESENT | A_DPL3 | A_SEGMENT | A_CODE | A_RW, F_LONG); /* 0x20 */

    tss.iomap_base = sizeof tss; /* no I/O permission bitmap */
    tss.ist[IST_DOUBLE_FAULT - 1] = (uint64_t)(uintptr_t)(df_stack + sizeof df_stack);

    uint64_t base = (uint64_t)(uintptr_t)&tss;
    uint64_t limit = sizeof tss - 1;
    gdt[5] = (limit & 0xFFFF) | ((base & 0xFFFFFF) << 16) |
             ((uint64_t)(A_PRESENT | A_TSS64) << 40) | (((limit >> 16) & 0xF) << 48) |
             (((base >> 24) & 0xFF) << 56);
    gdt[6] = base >> 32;

    struct gdt_pointer ptr = { sizeof gdt - 1, (uint64_t)(uintptr_t)gdt };

    /* Load the GDT, reload CS with a far return, then the data segments
     * and the task register. */
    __asm__ volatile(
        "lgdt %0\n\t"
        "pushq %1\n\t"
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n"
        "1:\n\t"
        "movw %w2, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%ss\n\t"
        "xorw %%ax, %%ax\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %w3, %%ax\n\t"
        "ltr %%ax\n\t"
        :
        : "m"(ptr), "i"(GDT_KERNEL_CODE), "i"(GDT_KERNEL_DATA), "i"(GDT_TSS)
        : "rax", "memory");
}

void tss_set_kernel_stack(uint64_t rsp0)
{
    tss.rsp[0] = rsp0;
}
