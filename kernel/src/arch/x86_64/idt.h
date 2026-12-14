#ifndef HYDROGEN_ARCH_X86_64_IDT_H
#define HYDROGEN_ARCH_X86_64_IDT_H

#include <stdint.h>

/* Saved state on interrupt entry, in stack order (lowest address first).
 * Must match isr.S exactly. */
struct interrupt_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector;
    uint64_t error_code;
    /* Pushed by the CPU. */
    uint64_t rip, cs, rflags, rsp, ss;
};

#define IRQ_BASE        32   /* first vector after the CPU exceptions */
#define VECTOR_TIMER    32
#define VECTOR_SYSCALL  0x80 /* reserved for a future int-based fallback */
#define VECTOR_SPURIOUS 0xFF

/* Handler for a non-exception vector. Returns the frame to resume, which
 * is normally the one it was given (a scheduler may return another). */
typedef struct interrupt_frame *(*irq_handler_fn)(struct interrupt_frame *frame);

void idt_init(void);
void idt_set_handler(uint8_t vector, irq_handler_fn handler);

/* Called from isr.S. */
struct interrupt_frame *interrupt_dispatch(struct interrupt_frame *frame);

/* Name of CPU exception `vector` (0-31), e.g. "#PF page fault". */
const char *exception_name(uint64_t vector);

/* When set, CPU exceptions raised in ring 3 go here instead of panicking
 * (the process is killed, ADR 0008). Returns the frame to resume. */
extern struct interrupt_frame *(*user_fault_hook)(struct interrupt_frame *frame);

/* Print a register dump (used by panics from exceptions). */
void interrupt_frame_dump(const struct interrupt_frame *frame);

#endif
