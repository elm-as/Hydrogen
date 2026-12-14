/* rm path...: remove files and empty directories. */
#include "hy.h"

int main(int argc, char **argv)
{
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        long r = hy_unlink(argv[i]);
        if (r < 0) {
            hy_printf("rm: %s: error %ld\n", argv[i], -r);
            rc = 1;
        }
    }
    return rc;
}
