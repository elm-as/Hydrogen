#ifndef HYDROGEN_FS_BLOCKDEV_H
#define HYDROGEN_FS_BLOCKDEV_H

#include <stdint.h>

/* A disk seen as an array of 512-byte sectors. read/write return 0 or a
 * negative HY_E* code. Implemented by the VirtIO driver in the kernel and
 * by a file-backed device in the host tests. */
#define SECTOR_SIZE 512

struct blockdev {
    const char *name;
    uint64_t sectors;
    int (*read)(struct blockdev *dev, uint64_t lba, uint32_t count, void *buf);
    int (*write)(struct blockdev *dev, uint64_t lba, uint32_t count, const void *buf);
    void *ctx;
};

#endif
