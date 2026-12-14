/* Interrupt entry stubs for all 256 vectors.
 *
 * Each stub makes the stack look the same (a dummy error code is pushed for
 * vectors where the CPU pushes none), pushes the vector number and jumps to
 * isr_common, which saves the general registers into a struct
 * interrupt_frame (arch/x86_64/idt.h) and calls interrupt_dispatch(frame).
 */

    .text
    .code64

/* Vectors where the CPU pushes an error code: 8, 10-14, 17, 21, 29, 30. */
.macro ISR_NOERR n
isr_stub_\n:
    pushq $0
    pushq $\n
    jmp isr_common
.endm

.macro ISR_ERR n
isr_stub_\n:
    pushq $\n
    jmp isr_common
.endm

.altmacro
.macro ISR_ANY n
  .if (\n == 8) || (\n >= 10 && \n <= 14) || (\n == 17) || (\n == 21) || (\n == 29) || (\n == 30)
    ISR_ERR %n
  .else
    ISR_NOERR %n
  .endif
.endm

.set i, 0
.rept 256
    ISR_ANY %i
    .set i, i + 1
.endr

isr_common:
    /* If we came from ring 3, switch to the kernel GS base (H3). */
    testb $3, 24(%rsp)          /* CS of the interrupted context */
    jz 1f
    swapgs
1:
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    cld
    movq %rsp, %rdi
    /* Align the stack for the C ABI; rbx is callee-saved. */
    movq %rsp, %rbx
    andq $-16, %rsp
    call interrupt_dispatch
    movq %rbx, %rsp
    /* interrupt_dispatch may return a different frame (task switch, H3). */
    movq %rax, %rsp
    jmp isr_return

/* Restore a saved interrupt frame at %rsp and return from the interrupt.
 * Also used to start new threads (H3). */
    .globl isr_return
isr_return:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16, %rsp              /* vector and error code */
    testb $3, 8(%rsp)           /* CS we are returning to */
    jz 2f
    swapgs
2:
    iretq

/* Table of stub addresses, used by idt.c to fill the IDT. */
    .section .rodata
    .balign 8
    .globl isr_stub_table
isr_stub_table:
.macro STUB_ADDR n
    .quad isr_stub_\n
.endm
.set i, 0
.rept 256
    STUB_ADDR %i
    .set i, i + 1
.endr
