/* Program entry (ADR 0008): rsp points at argc, then argv[] and envp[],
 * each NULL-terminated. Calls main(argc, argv) and exits with its result. */

    .text
    .globl _start
_start:
    xorl %ebp, %ebp             /* end of the frame-pointer chain */
    movq (%rsp), %rdi           /* argc */
    leaq 8(%rsp), %rsi          /* argv */
    andq $-16, %rsp             /* SysV: 16-byte aligned before the call (SSE spills) */
    call main
    movl %eax, %edi
    call hy_exit
    ud2
