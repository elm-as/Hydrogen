#ifndef HYDROGEN_DRIVERS_VIRTIO_BLK_H
#define HYDROGEN_DRIVERS_VIRTIO_BLK_H

#include "fs/blockdev.h"

/* Find and start the first VirtIO block device. NULL if there is none. */
struct blockdev *virtio_blk_init(void);

#endif
