/* H3 isolation test, started twice. Both copies use the same virtual
 * address for `secret`; each stores a value derived from its pid and
 * checks across many context switches that it still reads its own. */
#include "hy.h"

static volatile uint64_t secret;

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    long pid = hy_getpid();
    uint64_t mine = 0x1111111111111111ull * (uint64_t)pid;

    for (int round = 0; round < 10; round++) {
        secret = mine;
        hy_sleep_ms(20);
        if (secret != mine) {
            hy_printf("[isolate] FAIL pid %ld: secret at %p changed to %llx\n", pid,
                      (void *)&secret, (unsigned long long)secret);
            return 1;
        }
    }
    hy_printf("[isolate] pid %ld kept its value at %p across 10 switches\n", pid,
              (void *)&secret);
    return 0;
}
