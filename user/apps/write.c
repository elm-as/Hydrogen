/* write file words...: replace `file` with the words and a newline. */
#include "hy.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        hy_puts("usage: write fichier mots...\n");
        return 2;
    }
    long fd = hy_open(argv[1], HY_O_WRONLY | HY_O_CREAT | HY_O_TRUNC);
    if (fd < 0) {
        hy_printf("write: %s: error %ld\n", argv[1], -fd);
        return 1;
    }
    for (int i = 2; i < argc; i++) {
        hy_write((int)fd, argv[i], hy_strlen(argv[i]));
        hy_write((int)fd, i + 1 < argc ? " " : "\n", 1);
    }
    hy_close((int)fd);
    return 0;
}
