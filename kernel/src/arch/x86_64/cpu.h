#ifndef HYDROGEN_ARCH_X86_64_CPU_H
#define HYDROGEN_ARCH_X86_64_CPU_H

/* Stop this CPU for good. Interrupts are masked first so that `hlt` is not
 * woken up by anything except an NMI or SMI, hence the loop. */
__attribute__((noreturn)) static inline void cpu_halt_forever(void)
{
    __asm__ volatile("cli");
    for (;;) {
        __asm__ volatile("hlt");
    }
}

#endif
