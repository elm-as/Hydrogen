/* ls [path...]: list directories (default /). Directories end with '/'. */
#include "hy.h"

static int list(const char *path)
{
    long fd = hy_open(path, HY_O_RDONLY);
    if (fd < 0) {
        hy_printf("ls: %s: error %ld\n", path, -fd);
        return 1;
    }
    struct hy_dirent d;
    long r;
    while ((r = hy_readdir((int)fd, &d, sizeof d)) == 1) {
        hy_printf("%s%s\n", d.name, d.type == HY_TYPE_DIR ? "/" : "");
    }
    hy_close((int)fd);
    if (r == -HY_ENOTDIR) {
        hy_printf("%s\n", path);
        return 0;
    }
    return r < 0 ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return list("/");
    }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        rc |= list(argv[i]);
    }
    return rc;
}
