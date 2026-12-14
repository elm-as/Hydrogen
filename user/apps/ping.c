/* H3 test program: prints five numbered lines, sleeping between them.
 * Runs next to pong; interleaved output shows both make progress. */
#include "hy.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    long pid = hy_getpid();
    for (int i = 1; i <= 5; i++) {
        hy_printf("[ping] %d/5 (pid %ld)\n", i, pid);
        hy_sleep_ms(30);
    }
    hy_printf("[ping] done\n");
    return 0;
}
