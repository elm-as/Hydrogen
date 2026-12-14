/* mkdir dir...: create directories. */
#include "hy.h"

int main(int argc, char **argv)
{
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        long r = hy_mkdir(argv[i]);
        if (r < 0) {
            hy_printf("mkdir: %s: error %ld\n", argv[i], -r);
            rc = 1;
        }
    }
    return rc;
}
