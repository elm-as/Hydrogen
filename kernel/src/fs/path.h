#ifndef HYDROGEN_FS_PATH_H
#define HYDROGEN_FS_PATH_H

#include <stddef.h>

/* Normalize an absolute path: collapse repeated '/', drop "." and resolve
 * ".." (".." of "/" stays "/"). The result never ends with '/' unless it
 * is "/". Returns 0, -HY_EINVAL if not absolute, -HY_ENAMETOOLONG if the
 * result or a component is too long (ADR 0009). */
int path_normalize(const char *in, char *out, size_t size);

/* Index where the last component of a normalized path starts; its length
 * goes to *name_len (0 for "/"). */
size_t path_split_last(const char *path, size_t *name_len);

#endif
