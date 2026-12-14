/* cat file...: copy files to the console. */
#include "hy.h"

int main(int argc, char **argv)
{
    static char buf[4096];
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        long fd = hy_open(argv[i], HY_O_RDONLY);
        if (fd < 0) {
            hy_printf("cat: %s: error %ld\n", argv[i], -fd);
            rc = 1;
            continue;
        }
        long n;
        while ((n = hy_read((int)fd, buf, sizeof buf)) > 0) {
            hy_write(1, buf, (size_t)n);
        }
        if (n < 0) {
            hy_printf("cat: %s: error %ld\n", argv[i], -n);
            rc = 1;
        }
        hy_close((int)fd);
    }
    return rc;
}
