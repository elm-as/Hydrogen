/* H3 test program: prints five numbered lines, sleepong between them.
 * Runs next to ping; interleaved output shows both make progress. */
#include "hy.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    long pid = hy_getpid();
    for (int i = 1; i <= 5; i++) {
        hy_printf("[pong] %d/5 (pid %ld)\n", i, pid);
        hy_sleep_ms(30);
    }
    hy_printf("[pong] done\n");
    return 7; /* non-zero on purpose: the kernel must report it */
}
