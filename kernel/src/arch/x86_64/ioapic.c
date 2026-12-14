/* ACPI MADT parsing and I/O APIC routing of legacy ISA interrupts
 * (ADR 0010). Only what the console needs: the first I/O APIC and the
 * interrupt source overrides that remap ISA IRQs. */

#include "arch/x86_64/ioapic.h"

#include "console/console.h"
#include "lib/string.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

struct sdt_header {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem[6];
    char oem_table[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} __attribute__((packed));

struct rsdp {
    char signature[8];
    uint8_t checksum;
    char oem[6];
    uint8_t revision;
    uint32_t rsdt;
    uint32_t length;
    uint64_t xsdt;
    uint8_t ext_checksum;
    uint8_t reserved[3];
} __attribute__((packed));

#define MAX_OVERRIDES 16

static volatile uint32_t *ioapic;
static uint32_t ioapic_gsi_base;
static uint32_t ioapic_pins;
static struct {
    uint8_t irq;
    uint32_t gsi;
    uint16_t flags;
} overrides[MAX_OVERRIDES];
static size_t override_count;

static bool checksum_ok(const void *p, size_t len)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        sum = (uint8_t)(sum + ((const uint8_t *)p)[i]);
    }
    return sum == 0;
}

/* ACPI tables are in memory the firmware reserved; the HHDM may not cover
 * every such region, so each table is mapped explicitly. */
static const struct sdt_header *map_table(uint64_t phys)
{
    const struct sdt_header *h = vmm_map_mmio(phys, sizeof *h);
    uint32_t len = h->length;
    if (len < sizeof *h || len > (1u << 20)) {
        return NULL;
    }
    h = vmm_map_mmio(phys, len);
    return checksum_ok(h, len) ? h : NULL;
}

static const struct sdt_header *find_madt(const void *rsdp_virt)
{
    const struct rsdp *r = rsdp_virt;
    if (memcmp(r->signature, "RSD PTR ", 8) != 0 || !checksum_ok(r, 20)) {
        return NULL;
    }
    bool xsdt = r->revision >= 2 && r->xsdt != 0;
    const struct sdt_header *root = map_table(xsdt ? r->xsdt : r->rsdt);
    if (root == NULL) {
        return NULL;
    }
    size_t entry = xsdt ? 8 : 4;
    size_t count = (root->length - sizeof *root) / entry;
    const uint8_t *p = (const uint8_t *)(root + 1);
    for (size_t i = 0; i < count; i++) {
        uint64_t phys = 0;
        memcpy(&phys, p + i * entry, entry);
        const struct sdt_header *t = map_table(phys);
        if (t != NULL && memcmp(t->signature, "APIC", 4) == 0) {
            return t;
        }
    }
    return NULL;
}

static uint32_t io_read(uint32_t reg)
{
    ioapic[0] = reg;
    return ioapic[4];
}

static void io_write(uint32_t reg, uint32_t value)
{
    ioapic[0] = reg;
    ioapic[4] = value;
}

bool ioapic_init(const void *rsdp)
{
    if (rsdp == NULL) {
        kprintf("[ioapic] no ACPI RSDP\n");
        return false;
    }
    const struct sdt_header *madt = find_madt(rsdp);
    if (madt == NULL) {
        kprintf("[ioapic] no valid MADT\n");
        return false;
    }
    const uint8_t *p = (const uint8_t *)madt + 44;
    const uint8_t *end = (const uint8_t *)madt + madt->length;
    uint64_t io_phys = 0;
    while (p + 2 <= end && p[1] >= 2 && p + p[1] <= end) {
        if (p[0] == 1 && p[1] >= 12 && io_phys == 0) {
            uint32_t addr, gsi;
            memcpy(&addr, p + 4, 4);
            memcpy(&gsi, p + 8, 4);
            io_phys = addr;
            ioapic_gsi_base = gsi;
        } else if (p[0] == 2 && p[1] >= 10 && override_count < MAX_OVERRIDES) {
            overrides[override_count].irq = p[3];
            memcpy(&overrides[override_count].gsi, p + 4, 4);
            memcpy(&overrides[override_count].flags, p + 8, 2);
            override_count++;
        }
        p += p[1];
    }
    if (io_phys == 0) {
        kprintf("[ioapic] MADT lists no I/O APIC\n");
        return false;
    }
    ioapic = vmm_map_mmio(io_phys, 0x20);
    ioapic_pins = ((io_read(1) >> 16) & 0xFF) + 1;
    for (uint32_t i = 0; i < ioapic_pins; i++) {
        io_write(0x10 + 2 * i, 1u << 16); /* masked */
        io_write(0x11 + 2 * i, 0);
    }
    kprintf("[ioapic] at %p, GSI %u-%u, %zu ISA overrides\n", (void *)io_phys, ioapic_gsi_base,
            ioapic_gsi_base + ioapic_pins - 1, override_count);
    return true;
}

bool ioapic_route_isa(uint8_t irq, uint8_t vector)
{
    if (ioapic == NULL) {
        return false;
    }
    uint32_t gsi = irq;
    uint16_t flags = 0;
    for (size_t i = 0; i < override_count; i++) {
        if (overrides[i].irq == irq) {
            gsi = overrides[i].gsi;
            flags = overrides[i].flags;
        }
    }
    if (gsi < ioapic_gsi_base || gsi >= ioapic_gsi_base + ioapic_pins) {
        return false;
    }
    uint32_t low = vector;
    if ((flags & 3) == 3) {
        low |= 1u << 13; /* active low */
    }
    if (((flags >> 2) & 3) == 3) {
        low |= 1u << 15; /* level triggered */
    }
    uint32_t pin = gsi - ioapic_gsi_base;
    io_write(0x11 + 2 * pin, 0); /* destination: local APIC 0 */
    io_write(0x10 + 2 * pin, low);
    return true;
}
