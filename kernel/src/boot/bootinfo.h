#ifndef HYDROGEN_BOOT_BOOTINFO_H
#define HYDROGEN_BOOT_BOOTINFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console/fb.h"

/* Memory map entry types, independent of the boot protocol. */
enum mem_type {
    MEM_USABLE,
    MEM_RESERVED,
    MEM_ACPI_RECLAIMABLE,
    MEM_ACPI_NVS,
    MEM_BAD,
    MEM_BOOTLOADER_RECLAIMABLE,
    MEM_KERNEL_AND_MODULES,
    MEM_FRAMEBUFFER,
    MEM_RESERVED_MAPPED,
};

struct mem_region {
    uint64_t base;
    uint64_t length;
    enum mem_type type;
};

#define BOOTINFO_MAX_REGIONS 256
#define BOOTINFO_MAX_MODULES 8

struct boot_module {
    const void *data; /* HHDM-mapped */
    uint64_t size;
    const char *path;
};

/* Everything the kernel takes from the bootloader, checked and copied.
 * No other code reads Limine structures directly. */
struct boot_info {
    const char *bootloader_name;
    const char *bootloader_version;
    const char *cmdline; /* never NULL, may be "" */

    uint64_t hhdm_offset;
    uint64_t kernel_phys_base;
    uint64_t kernel_virt_base;

    size_t region_count;
    struct mem_region regions[BOOTINFO_MAX_REGIONS];
    uint64_t usable_bytes;

    bool has_framebuffer;
    struct fb_info framebuffer;

    const void *rsdp; /* HHDM-mapped ACPI RSDP, NULL if absent */

    size_t module_count;
    struct boot_module modules[BOOTINFO_MAX_MODULES];
};

/* Validate the bootloader's responses and fill `out`. On failure returns
 * false and points *why at a description; the caller decides to panic.
 * A missing or unusable framebuffer is not a failure (serial still works). */
bool bootinfo_collect(struct boot_info *out, const char **why);

const char *mem_type_name(enum mem_type type);

#endif
