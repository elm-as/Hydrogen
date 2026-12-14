#ifndef HYDROGEN_DRIVERS_PCI_H
#define HYDROGEN_DRIVERS_PCI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* PCI configuration access through ports 0xCF8/0xCFC (ADR 0009). */

#define PCI_MAX_DEVICES 64

struct pci_device {
    uint8_t bus, dev, fn;
    uint16_t vendor, device;
    uint8_t class_code, subclass, prog_if;
};

uint32_t pci_read32(const struct pci_device *d, uint8_t offset);
uint16_t pci_read16(const struct pci_device *d, uint8_t offset);
uint8_t pci_read8(const struct pci_device *d, uint8_t offset);
void pci_write16(const struct pci_device *d, uint8_t offset, uint16_t value);

/* Scan every bus and log the devices found. */
void pci_init(void);
size_t pci_device_count(void);
const struct pci_device *pci_device_at(size_t i);
const struct pci_device *pci_find(uint16_t vendor, uint16_t device);

/* Physical address of memory BAR `index` (handles 64-bit BARs), 0 if the
 * BAR is absent or an I/O BAR. */
uint64_t pci_bar_address(const struct pci_device *d, int index);

/* Turn on memory decoding and bus mastering (DMA). */
void pci_enable_dma(const struct pci_device *d);

#endif
