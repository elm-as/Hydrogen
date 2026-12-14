#include "arch/x86_64/idt.h"

#include <stdbool.h>
#include <stddef.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/gdt.h"
#include "console/console.h"
#include "panic.h"

struct __attribute__((packed)) idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
};

struct __attribute__((packed)) idt_pointer {
    uint16_t limit;
    uint64_t base;
};

#define GATE_INTERRUPT 0x8E /* present, DPL 0, 64-bit interrupt gate */

extern const uint64_t isr_stub_table[256];

static struct idt_entry idt[256];
static irq_handler_fn handlers[256];

/* Optional hook so a fault in user mode kills the process instead of the
 * kernel (installed by H3). Returns the frame to resume. */
struct interrupt_frame *(*user_fault_hook)(struct interrupt_frame *frame);

static const char *const exception_names[32] = {
    "#DE divide error", "#DB debug", "NMI", "#BP breakpoint",
    "#OF overflow", "#BR bound range", "#UD invalid opcode", "#NM device not available",
    "#DF double fault", "coprocessor segment overrun", "#TS invalid TSS", "#NP segment not present",
    "#SS stack fault", "#GP general protection", "#PF page fault", "reserved 15",
    "#MF x87 error", "#AC alignment check", "#MC machine check", "#XM SIMD error",
    "#VE virtualization", "#CP control protection", "reserved 22", "reserved 23",
    "reserved 24", "reserved 25", "reserved 26", "reserved 27",
    "#HV hypervisor injection", "#VC VMM communication", "#SX security", "reserved 31",
};

static void set_gate(uint8_t vector, uint64_t handler, uint8_t ist)
{
    idt[vector] = (struct idt_entry){
        .offset_low = handler & 0xFFFF,
        .selector = GDT_KERNEL_CODE,
        .ist = ist,
        .type_attr = GATE_INTERRUPT,
        .offset_mid = (handler >> 16) & 0xFFFF,
        .offset_high = (uint32_t)(handler >> 32),
        .reserved = 0,
    };
}

void idt_init(void)
{
    for (unsigned v = 0; v < 256; v++) {
        set_gate((uint8_t)v, isr_stub_table[v], v == 8 ? IST_DOUBLE_FAULT : 0);
    }
    struct idt_pointer ptr = { sizeof idt - 1, (uint64_t)(uintptr_t)idt };
    __asm__ volatile("lidt %0" : : "m"(ptr));
}

void idt_set_handler(uint8_t vector, irq_handler_fn handler)
{
    ASSERT(vector >= IRQ_BASE);
    handlers[vector] = handler;
}

void interrupt_frame_dump(const struct interrupt_frame *f)
{
    kprintf("  rip %p  cs %04llx  rflags %016llx\n", (void *)f->rip,
            (unsigned long long)f->cs, (unsigned long long)f->rflags);
    kprintf("  rsp %p  ss %04llx  error %llx\n", (void *)f->rsp,
            (unsigned long long)f->ss, (unsigned long long)f->error_code);
    kprintf("  rax %016llx rbx %016llx rcx %016llx rdx %016llx\n",
            (unsigned long long)f->rax, (unsigned long long)f->rbx,
            (unsigned long long)f->rcx, (unsigned long long)f->rdx);
    kprintf("  rsi %016llx rdi %016llx rbp %016llx\n", (unsigned long long)f->rsi,
            (unsigned long long)f->rdi, (unsigned long long)f->rbp);
    kprintf("  cr2 %016llx cr3 %016llx\n", (unsigned long long)read_cr2(),
            (unsigned long long)read_cr3());
}

static void describe_page_fault(uint64_t err, char *buf)
{
    /* Bits: P (protection vs not-present), W, U, RSVD, I (instruction fetch). */
    const char *parts[5] = {
        (err & 1) ? "protection-violation" : "not-present",
        (err & 2) ? "write" : "read",
        (err & 4) ? "user" : "kernel",
        (err & 8) ? "reserved-bit" : NULL,
        (err & 16) ? "instruction-fetch" : NULL,
    };
    char *p = buf;
    for (int i = 0; i < 5; i++) {
        if (parts[i] == NULL) {
            continue;
        }
        if (p != buf) {
            *p++ = ' ';
        }
        for (const char *s = parts[i]; *s; s++) {
            *p++ = *s;
        }
    }
    *p = '\0';
}

static struct interrupt_frame *exception(struct interrupt_frame *f)
{
    if ((f->cs & 3) == 3 && user_fault_hook != NULL) {
        return user_fault_hook(f);
    }

    interrupt_frame_dump(f);
    if (f->vector == 14) {
        char what[96];
        describe_page_fault(f->error_code, what);
        panic("exception %s at %p: address %p, %s", exception_names[14],
              (void *)f->rip, (void *)read_cr2(), what);
    }
    panic("exception %s at %p, error code %llx", exception_names[f->vector],
          (void *)f->rip, (unsigned long long)f->error_code);
}

struct interrupt_frame *interrupt_dispatch(struct interrupt_frame *f)
{
    if (f->vector < 32) {
        return exception(f);
    }
    irq_handler_fn h = handlers[f->vector];
    if (h != NULL) {
        return h(f);
    }
    if (f->vector == VECTOR_SPURIOUS) {
        return f; /* spurious APIC interrupt: no EOI */
    }
    panic("unexpected interrupt vector %llu", (unsigned long long)f->vector);
}
