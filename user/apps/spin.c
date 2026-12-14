/* H3 test program: burns CPU without making a system call for a long
 * stretch. Other programs can only progress meanwhile if the kernel
 * preempts it on the timer (ADR 0008). */
#include "hy.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    hy_printf("[spin] start\n");
    volatile uint64_t x = 0;
    for (uint64_t i = 0; i < 400000000ull; i++) {
        x += i;
    }
    hy_printf("[spin] done\n");
    return 0;
}
