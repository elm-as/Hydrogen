#include "drivers/pci.h"

#include "arch/x86_64/io.h"
#include "console/console.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC

static struct pci_device devices[PCI_MAX_DEVICES];
static size_t device_count;

static uint32_t address(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t offset)
{
    return 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) | ((uint32_t)fn << 8) |
           (offset & 0xFCu);
}

static uint32_t raw_read32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t offset)
{
    outl(PCI_CONFIG_ADDRESS, address(bus, dev, fn, offset));
    return inl(PCI_CONFIG_DATA);
}

uint32_t pci_read32(const struct pci_device *d, uint8_t offset)
{
    return raw_read32(d->bus, d->dev, d->fn, offset);
}

uint16_t pci_read16(const struct pci_device *d, uint8_t offset)
{
    return (uint16_t)(pci_read32(d, offset) >> ((offset & 2) * 8));
}

uint8_t pci_read8(const struct pci_device *d, uint8_t offset)
{
    return (uint8_t)(pci_read32(d, offset) >> ((offset & 3) * 8));
}

void pci_write16(const struct pci_device *d, uint8_t offset, uint16_t value)
{
    uint32_t v = pci_read32(d, offset);
    uint32_t shift = (offset & 2) * 8;
    v = (v & ~(0xFFFFu << shift)) | ((uint32_t)value << shift);
    outl(PCI_CONFIG_ADDRESS, address(d->bus, d->dev, d->fn, offset));
    outl(PCI_CONFIG_DATA, v);
}

static void add_function(uint8_t bus, uint8_t dev, uint8_t fn)
{
    uint32_t id = raw_read32(bus, dev, fn, 0x00);
    if ((id & 0xFFFF) == 0xFFFF) {
        return;
    }
    uint32_t class_reg = raw_read32(bus, dev, fn, 0x08);
    struct pci_device d = {
        .bus = bus, .dev = dev, .fn = fn,
        .vendor = (uint16_t)id, .device = (uint16_t)(id >> 16),
        .class_code = (uint8_t)(class_reg >> 24),
        .subclass = (uint8_t)(class_reg >> 16),
        .prog_if = (uint8_t)(class_reg >> 8),
    };
    kprintf("[pci] %02x:%02x.%u %04x:%04x class %02x.%02x.%02x\n", bus, dev, fn, d.vendor,
            d.device, d.class_code, d.subclass, d.prog_if);
    if (device_count < PCI_MAX_DEVICES) {
        devices[device_count++] = d;
    }
}

void pci_init(void)
{
    device_count = 0;
    for (unsigned bus = 0; bus < 256; bus++) {
        for (uint8_t dev = 0; dev < 32; dev++) {
            if ((raw_read32((uint8_t)bus, dev, 0, 0x00) & 0xFFFF) == 0xFFFF) {
                continue;
            }
            uint8_t header = (uint8_t)(raw_read32((uint8_t)bus, dev, 0, 0x0C) >> 16);
            uint8_t fns = (header & 0x80) ? 8 : 1;
            for (uint8_t fn = 0; fn < fns; fn++) {
                add_function((uint8_t)bus, dev, fn);
            }
        }
    }
    kprintf("[pci] %zu functions found\n", device_count);
}

size_t pci_device_count(void)
{
    return device_count;
}

const struct pci_device *pci_device_at(size_t i)
{
    return i < device_count ? &devices[i] : NULL;
}

const struct pci_device *pci_find(uint16_t vendor, uint16_t device)
{
    for (size_t i = 0; i < device_count; i++) {
        if (devices[i].vendor == vendor && devices[i].device == device) {
            return &devices[i];
        }
    }
    return NULL;
}

uint64_t pci_bar_address(const struct pci_device *d, int index)
{
    if (index < 0 || index > 5) {
        return 0;
    }
    uint32_t lo = pci_read32(d, (uint8_t)(0x10 + 4 * index));
    if (lo & 1) {
        return 0; /* I/O space */
    }
    uint64_t addr = lo & ~0xFull;
    if (((lo >> 1) & 3) == 2 && index < 5) {
        addr |= (uint64_t)pci_read32(d, (uint8_t)(0x14 + 4 * index)) << 32;
    }
    return addr;
}

void pci_enable_dma(const struct pci_device *d)
{
    pci_write16(d, 0x04, pci_read16(d, 0x04) | 0x6);
}
