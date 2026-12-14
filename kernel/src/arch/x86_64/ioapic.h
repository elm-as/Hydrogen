#ifndef HYDROGEN_ARCH_IOAPIC_H
#define HYDROGEN_ARCH_IOAPIC_H

#include <stdbool.h>
#include <stdint.h>

/* Find the I/O APIC through the ACPI MADT. `rsdp` is the HHDM address
 * given by Limine. All pins start masked. */
bool ioapic_init(const void *rsdp);

/* Route ISA IRQ `irq` (after MADT overrides) to `vector` on CPU 0. */
bool ioapic_route_isa(uint8_t irq, uint8_t vector);

#endif
