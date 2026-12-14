/* `syscall` entry (ADR 0008).
 *
 * On entry: rcx = user rip, r11 = user rflags, rsp = user stack, IF/DF/TF
 * already cleared by SFMASK. GS still holds the user base, so swapgs first
 * to reach the per-CPU block (arch/x86_64/percpu.h):
 *   gs:0  kernel stack top of the current thread
 *   gs:8  scratch slot for the user rsp
 *
 * The entry builds a struct interrupt_frame identical to the one isr.S
 * builds for interrupts, so system calls return through the same
 * isr_return path, and a system call can switch threads by returning
 * another thread's frame. */

#define USER_DATA_SELECTOR 0x1b
#define USER_CODE_SELECTOR 0x23
#define SYSCALL_VECTOR     0x80

    .text
    .code64
    .globl syscall_entry
syscall_entry:
    swapgs
    movq %rsp, %gs:8
    movq %gs:0, %rsp

    pushq $USER_DATA_SELECTOR   /* ss */
    pushq %gs:8                 /* rsp */
    pushq %r11                  /* rflags */
    pushq $USER_CODE_SELECTOR   /* cs */
    pushq %rcx                  /* rip */
    pushq $0                    /* error code */
    pushq $SYSCALL_VECTOR       /* vector */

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
    movq %rsp, %rbx
    andq $-16, %rsp
    call syscall_dispatch
    movq %rax, %rsp
    jmp isr_return
