#ifndef HYDROGEN_FS_FAT32_H
#define HYDROGEN_FS_FAT32_H

#include <stdint.h>

#include "fs/blockdev.h"

struct filesystem;

/* Mount the FAT32 volume of `dev` (whole disk or first MBR partition).
 * Returns NULL and sets *out, or the reason the disk was not mounted. */
const char *fat32_mount(struct blockdev *dev, struct filesystem **out);
void fat32_unmount(struct filesystem *fs);
uint32_t fat32_cluster_bytes(struct filesystem *fs);

#endif
