#include "fs/path.h"

#include <hydrogen/syscall.h>

int path_normalize(const char *in, char *out, size_t size)
{
    if (in[0] != '/') {
        return -HY_EINVAL;
    }
    size_t len = 1;
    out[0] = '/';
    const char *p = in;

    while (*p != '\0') {
        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *start = p;
        while (*p != '\0' && *p != '/') {
            p++;
        }
        size_t n = (size_t)(p - start);
        if (n > HY_NAME_MAX) {
            return -HY_ENAMETOOLONG;
        }
        if (n == 1 && start[0] == '.') {
            continue;
        }
        if (n == 2 && start[0] == '.' && start[1] == '.') {
            /* Drop the last component; ".." of "/" is "/". */
            while (len > 1 && out[len - 1] != '/') {
                len--;
            }
            if (len > 1) {
                len--;
            }
            continue;
        }
        size_t need = len + (len > 1 ? 1 : 0) + n;
        if (need > HY_PATH_MAX || need + 1 > size) {
            return -HY_ENAMETOOLONG;
        }
        if (len > 1) {
            out[len++] = '/';
        }
        for (size_t i = 0; i < n; i++) {
            out[len++] = start[i];
        }
    }
    out[len] = '\0';
    return 0;
}

size_t path_split_last(const char *path, size_t *name_len)
{
    size_t len = 0;
    while (path[len] != '\0') {
        len++;
    }
    size_t slash = len;
    while (slash > 0 && path[slash - 1] != '/') {
        slash--;
    }
    *name_len = len - slash;
    return slash;
}
