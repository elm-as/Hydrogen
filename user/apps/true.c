/* true [status]: exit with 0, or with the number given. */
#include "hy.h"

int main(int argc, char **argv)
{
    int v = 0;
    if (argc > 1) {
        for (const char *p = argv[1]; *p >= '0' && *p <= '9'; p++) {
            v = v * 10 + (*p - '0');
        }
    }
    return v;
}
