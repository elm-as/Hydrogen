/* VirtIO 1.x block device over PCI (ADR 0009): one split virtqueue,
 * synchronous polled requests through a bounce buffer. */

#include "drivers/virtio_blk.h"

#include "arch/x86_64/cpu.h"
#include "console/console.h"
#include "drivers/pci.h"
#include "lib/string.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#include <hydrogen/syscall.h>

#define VIRTIO_VENDOR    0x1AF4
#define VIRTIO_BLK_MODERN 0x1042

#define CAP_VENDOR 0x09
#define CFG_COMMON 1
#define CFG_NOTIFY 2
#define CFG_DEVICE 4

#define STATUS_ACK         1
#define STATUS_DRIVER      2
#define STATUS_DRIVER_OK   4
#define STATUS_FEATURES_OK 8
#define STATUS_FAILED      0x80

#define DESC_NEXT  1
#define DESC_WRITE 2

#define REQ_IN  0
#define REQ_OUT 1

#define QUEUE_SIZE 8
#define BOUNCE_PAGES 8 /* largest transfer: 32 KiB = 64 sectors */

struct common_cfg {
    uint32_t device_feature_select;
    uint32_t device_feature;
    uint32_t driver_feature_select;
    uint32_t driver_feature;
    uint16_t msix_config;
    uint16_t num_queues;
    uint8_t device_status;
    uint8_t config_generation;
    uint16_t queue_select;
    uint16_t queue_size;
    uint16_t queue_msix_vector;
    uint16_t queue_enable;
    uint16_t queue_notify_off;
    uint64_t queue_desc;
    uint64_t queue_driver;
    uint64_t queue_device;
} __attribute__((packed));

struct vq_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
};

struct vq_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[QUEUE_SIZE];
};

struct vq_used {
    uint16_t flags;
    uint16_t idx;
    struct {
        uint32_t id;
        uint32_t len;
    } ring[QUEUE_SIZE];
};

struct blk_req_header {
    uint32_t type;
    uint32_t reserved;
    uint64_t sector;
};

static volatile struct common_cfg *common;
static volatile uint16_t *notify;
static volatile struct vq_desc *desc;
static volatile struct vq_avail *avail;
static volatile struct vq_used *used;
static uint64_t desc_pa, avail_pa, used_pa;
static uint16_t last_used;
static uint64_t bounce_pa; /* BOUNCE_PAGES pages of data */
static uint64_t meta_pa;   /* request header at 0, status byte at 64 */
static struct blockdev disk;

static void *map_cap_region(const struct pci_device *d, uint8_t cap, uint32_t *extra)
{
    uint8_t bar = pci_read8(d, (uint8_t)(cap + 4));
    uint32_t offset = pci_read32(d, (uint8_t)(cap + 8));
    uint32_t length = pci_read32(d, (uint8_t)(cap + 12));
    if (extra != NULL) {
        *extra = pci_read32(d, (uint8_t)(cap + 16));
    }
    uint64_t base = pci_bar_address(d, bar);
    if (base == 0 || length == 0) {
        return NULL;
    }
    return vmm_map_mmio(base + offset, length);
}

static int do_request(uint32_t type, uint64_t lba, uint32_t count, void *buf)
{
    uint8_t *meta = phys_to_virt(meta_pa);
    struct blk_req_header *hdr = (struct blk_req_header *)meta;
    volatile uint8_t *status = meta + 64;
    uint32_t bytes = count * SECTOR_SIZE;

    hdr->type = type;
    hdr->reserved = 0;
    hdr->sector = lba;
    *status = 0xFF;
    if (type == REQ_OUT) {
        memcpy(phys_to_virt(bounce_pa), buf, bytes);
    }

    desc[0] = (struct vq_desc){ meta_pa, sizeof *hdr, DESC_NEXT, 1 };
    desc[1] = (struct vq_desc){ bounce_pa, bytes,
                                (uint16_t)(DESC_NEXT | (type == REQ_IN ? DESC_WRITE : 0)), 2 };
    desc[2] = (struct vq_desc){ meta_pa + 64, 1, DESC_WRITE, 0 };

    avail->ring[avail->idx % QUEUE_SIZE] = 0;
    __asm__ volatile("mfence" ::: "memory");
    avail->idx = (uint16_t)(avail->idx + 1);
    __asm__ volatile("mfence" ::: "memory");
    *notify = 0;

    /* Polled: the device answers quickly under QEMU (ADR 0009). */
    while (used->idx == last_used) {
        __asm__ volatile("pause" ::: "memory");
    }
    last_used = used->idx;

    if (*status != 0) {
        kprintf("[virtio-blk] %s of sector %llu failed, status %u\n",
                type == REQ_IN ? "read" : "write", (unsigned long long)lba, *status);
        return -HY_EIO;
    }
    if (type == REQ_IN) {
        memcpy(buf, phys_to_virt(bounce_pa), bytes);
    }
    return 0;
}

static int transfer(uint32_t type, uint64_t lba, uint32_t count, uint8_t *buf)
{
    if (lba + count < lba || lba + count > disk.sectors) {
        return -HY_EINVAL;
    }
    const uint32_t chunk_max = BOUNCE_PAGES * PAGE_SIZE / SECTOR_SIZE;
    while (count > 0) {
        uint32_t chunk = count < chunk_max ? count : chunk_max;
        /* One request at a time on one CPU: no other thread may use the
         * queue until this one completes. */
        uint64_t flags = cpu_save_flags_cli();
        int r = do_request(type, lba, chunk, buf);
        cpu_restore_flags(flags);
        if (r != 0) {
            return r;
        }
        lba += chunk;
        count -= chunk;
        buf += (size_t)chunk * SECTOR_SIZE;
    }
    return 0;
}

static int blk_read(struct blockdev *dev, uint64_t lba, uint32_t count, void *buf)
{
    (void)dev;
    return transfer(REQ_IN, lba, count, buf);
}

static int blk_write(struct blockdev *dev, uint64_t lba, uint32_t count, const void *buf)
{
    (void)dev;
    return transfer(REQ_OUT, lba, count, (uint8_t *)(uintptr_t)buf);
}

static uint64_t zeroed_frame(void)
{
    uint64_t pa = pmm_alloc();
    if (pa != 0) {
        memset(phys_to_virt(pa), 0, PAGE_SIZE);
    }
    return pa;
}

struct blockdev *virtio_blk_init(void)
{
    const struct pci_device *d = pci_find(VIRTIO_VENDOR, VIRTIO_BLK_MODERN);
    if (d == NULL) {
        kprintf("[virtio-blk] no device\n");
        return NULL;
    }
    pci_enable_dma(d);

    volatile uint8_t *device_cfg = NULL;
    uint32_t notify_mult = 0;
    uint8_t cap = (pci_read16(d, 0x06) & 0x10) ? (pci_read8(d, 0x34) & 0xFC) : 0;
    while (cap != 0) {
        if (pci_read8(d, cap) == CAP_VENDOR) {
            uint8_t type = pci_read8(d, (uint8_t)(cap + 3));
            if (type == CFG_COMMON && common == NULL) {
                common = map_cap_region(d, cap, NULL);
            } else if (type == CFG_NOTIFY && notify == NULL) {
                notify = map_cap_region(d, cap, &notify_mult);
            } else if (type == CFG_DEVICE && device_cfg == NULL) {
                device_cfg = map_cap_region(d, cap, NULL);
            }
        }
        cap = pci_read8(d, (uint8_t)(cap + 1)) & 0xFC;
    }
    if (common == NULL || notify == NULL || device_cfg == NULL) {
        kprintf("[virtio-blk] missing capability structures\n");
        return NULL;
    }

    common->device_status = 0;
    while (common->device_status != 0) {
        __asm__ volatile("pause");
    }
    common->device_status = STATUS_ACK;
    common->device_status = STATUS_ACK | STATUS_DRIVER;

    common->device_feature_select = 1;
    if (!(common->device_feature & 1)) { /* VIRTIO_F_VERSION_1 is bit 32 */
        kprintf("[virtio-blk] device lacks VIRTIO_F_VERSION_1\n");
        common->device_status = STATUS_FAILED;
        return NULL;
    }
    common->driver_feature_select = 0;
    common->driver_feature = 0;
    common->driver_feature_select = 1;
    common->driver_feature = 1;
    common->device_status = STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK;
    if (!(common->device_status & STATUS_FEATURES_OK)) {
        kprintf("[virtio-blk] features refused\n");
        common->device_status = STATUS_FAILED;
        return NULL;
    }

    common->queue_select = 0;
    if (common->queue_size < 3) {
        kprintf("[virtio-blk] queue 0 too small\n");
        return NULL;
    }
    common->queue_size = QUEUE_SIZE;
    desc_pa = zeroed_frame();
    avail_pa = zeroed_frame();
    used_pa = zeroed_frame();
    meta_pa = zeroed_frame();
    bounce_pa = pmm_alloc_contiguous(BOUNCE_PAGES);
    if (desc_pa == 0 || avail_pa == 0 || used_pa == 0 || meta_pa == 0 || bounce_pa == 0) {
        kprintf("[virtio-blk] out of memory\n");
        return NULL;
    }
    desc = phys_to_virt(desc_pa);
    avail = phys_to_virt(avail_pa);
    used = phys_to_virt(used_pa);
    common->queue_desc = desc_pa;
    common->queue_driver = avail_pa;
    common->queue_device = used_pa;
    notify = (volatile uint16_t *)((volatile uint8_t *)notify +
                                   (uint64_t)common->queue_notify_off * notify_mult);
    common->queue_enable = 1;
    common->device_status = STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK | STATUS_DRIVER_OK;

    uint64_t capacity = *(volatile uint64_t *)device_cfg;
    disk = (struct blockdev){
        .name = "virtio0",
        .sectors = capacity,
        .read = blk_read,
        .write = blk_write,
    };
    kprintf("[virtio-blk] %02x:%02x.%u: %llu sectors (%llu MiB)\n", d->bus, d->dev, d->fn,
            (unsigned long long)capacity, (unsigned long long)(capacity >> 11));
    return &disk;
}
