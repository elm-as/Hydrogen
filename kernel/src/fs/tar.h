#ifndef HYDROGEN_FS_TAR_H
#define HYDROGEN_FS_TAR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <hydrogen/syscall.h>

/* POSIX ustar reader for the initramfs (ADR 0009). */

struct tar_entry {
    char path[HY_PATH_MAX + 1]; /* normalized, absolute ("/bin/ping") */
    uint32_t type;              /* HY_TYPE_FILE or HY_TYPE_DIR */
    const uint8_t *data;
    uint64_t size;
};

/* Parse the archive. With entries == NULL only counts them. Returns NULL
 * and sets *count, or a reason for rejecting the archive. */
const char *tar_parse(const void *data, size_t size, struct tar_entry *entries, size_t max,
                      size_t *count);

/* Read-only filesystem over a parsed archive (kernel only). */
struct filesystem;
const char *tarfs_create(const void *data, size_t size, struct filesystem **out);

#endif
