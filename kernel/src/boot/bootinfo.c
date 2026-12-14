#include "boot/bootinfo.h"

#include <limine.h>

#define HYDROGEN_LIMINE_BASE_REVISION 6

/* Limine scans the executable for requests between these markers. `used` and
 * the dedicated sections keep the linker from dropping them; `volatile`
 * because the bootloader writes the responses before the kernel runs. */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] =
    LIMINE_BASE_REVISION(HYDROGEN_LIMINE_BASE_REVISION);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_bootloader_info_request bootloader_info_req = {
    .id = LIMINE_BOOTLOADER_INFO_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_cmdline_request cmdline_req = {
    .id = LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_req = {
    .id = LIMINE_HHDM_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_req = {
    .id = LIMINE_MEMMAP_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_req = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_address_request kaddr_req = {
    .id = LIMINE_EXECUTABLE_ADDRESS_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_req = {
    .id = LIMINE_RSDP_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request module_req = {
    .id = LIMINE_MODULE_REQUEST_ID, .revision = 0,
};

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end[] = LIMINE_REQUESTS_END_MARKER;

const char *mem_type_name(enum mem_type type)
{
    switch (type) {
    case MEM_USABLE:                 return "usable";
    case MEM_RESERVED:               return "reserved";
    case MEM_ACPI_RECLAIMABLE:       return "acpi-reclaimable";
    case MEM_ACPI_NVS:               return "acpi-nvs";
    case MEM_BAD:                    return "bad";
    case MEM_BOOTLOADER_RECLAIMABLE: return "bootloader-reclaimable";
    case MEM_KERNEL_AND_MODULES:     return "kernel+modules";
    case MEM_FRAMEBUFFER:            return "framebuffer";
    case MEM_RESERVED_MAPPED:        return "reserved-mapped";
    }
    return "?";
}

static bool convert_type(uint64_t limine_type, enum mem_type *out)
{
    switch (limine_type) {
    case LIMINE_MEMMAP_USABLE:                 *out = MEM_USABLE; return true;
    case LIMINE_MEMMAP_RESERVED:               *out = MEM_RESERVED; return true;
    case LIMINE_MEMMAP_ACPI_RECLAIMABLE:       *out = MEM_ACPI_RECLAIMABLE; return true;
    case LIMINE_MEMMAP_ACPI_NVS:               *out = MEM_ACPI_NVS; return true;
    case LIMINE_MEMMAP_BAD_MEMORY:             *out = MEM_BAD; return true;
    case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE: *out = MEM_BOOTLOADER_RECLAIMABLE; return true;
    case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES: *out = MEM_KERNEL_AND_MODULES; return true;
    case LIMINE_MEMMAP_FRAMEBUFFER:            *out = MEM_FRAMEBUFFER; return true;
    case LIMINE_MEMMAP_RESERVED_MAPPED:        *out = MEM_RESERVED_MAPPED; return true;
    default:                                   return false;
    }
}

#define PAGE_SIZE 4096u

static bool collect_memmap(struct boot_info *bi, const char **why)
{
    struct limine_memmap_response *r = memmap_req.response;

    if (r == NULL) {
        *why = "no memory map from the bootloader";
        return false;
    }
    if (r->entry_count == 0 || r->entries == NULL) {
        *why = "memory map is empty";
        return false;
    }
    if (r->entry_count > BOOTINFO_MAX_REGIONS) {
        *why = "memory map has more entries than BOOTINFO_MAX_REGIONS";
        return false;
    }

    uint64_t prev_end = 0;
    bi->usable_bytes = 0;
    for (uint64_t i = 0; i < r->entry_count; i++) {
        struct limine_memmap_entry *e = r->entries[i];
        struct mem_region *m = &bi->regions[i];

        if (e == NULL) {
            *why = "memory map entry pointer is NULL";
            return false;
        }
        if (!convert_type(e->type, &m->type)) {
            *why = "memory map entry has an unknown type";
            return false;
        }
        if (e->length == 0 || e->base + e->length < e->base) {
            *why = "memory map entry is empty or wraps around";
            return false;
        }
        /* The protocol promises sorted, non-overlapping entries. */
        if (i > 0 && e->base < prev_end) {
            *why = "memory map entries overlap or are not sorted";
            return false;
        }
        if (m->type == MEM_USABLE &&
            ((e->base | e->length) & (PAGE_SIZE - 1)) != 0) {
            *why = "usable memory region is not page aligned";
            return false;
        }
        m->base = e->base;
        m->length = e->length;
        prev_end = e->base + e->length;
        if (m->type == MEM_USABLE) {
            bi->usable_bytes += e->length;
        }
    }
    bi->region_count = r->entry_count;

    if (bi->usable_bytes == 0) {
        *why = "memory map has no usable memory";
        return false;
    }
    return true;
}

static bool mask_ok(uint8_t size, uint8_t shift)
{
    return size == 8 && shift <= 24 && shift % 8 == 0;
}

/* Fills bi->framebuffer when a usable one exists. Never fails the boot. */
static void collect_framebuffer(struct boot_info *bi)
{
    struct limine_framebuffer_response *r = framebuffer_req.response;

    bi->has_framebuffer = false;
    if (r == NULL || r->framebuffer_count == 0 || r->framebuffers == NULL) {
        return;
    }
    struct limine_framebuffer *f = r->framebuffers[0];
    if (f == NULL || f->address == NULL || f->bpp != 32 ||
        f->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        f->width == 0 || f->height == 0 ||
        f->width > 16384 || f->height > 16384 ||
        f->pitch < f->width * 4 ||
        !mask_ok(f->red_mask_size, f->red_mask_shift) ||
        !mask_ok(f->green_mask_size, f->green_mask_shift) ||
        !mask_ok(f->blue_mask_size, f->blue_mask_shift)) {
        return;
    }

    bi->framebuffer = (struct fb_info){
        .base = f->address,
        .width = (uint32_t)f->width,
        .height = (uint32_t)f->height,
        .pitch = (uint32_t)f->pitch,
        .red_shift = f->red_mask_shift,
        .green_shift = f->green_mask_shift,
        .blue_shift = f->blue_mask_shift,
    };
    bi->has_framebuffer = true;
}

static void collect_modules(struct boot_info *bi)
{
    struct limine_module_response *r = module_req.response;

    bi->module_count = 0;
    if (r == NULL || r->modules == NULL) {
        return;
    }
    for (uint64_t i = 0; i < r->module_count && bi->module_count < BOOTINFO_MAX_MODULES; i++) {
        struct limine_file *f = r->modules[i];
        if (f == NULL || f->address == NULL) {
            continue;
        }
        bi->modules[bi->module_count++] = (struct boot_module){
            .data = f->address,
            .size = f->size,
            .path = f->path != NULL ? f->path : "",
        };
    }
}

bool bootinfo_collect(struct boot_info *bi, const char **why)
{
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
        *why = "bootloader does not support Limine base revision 6";
        return false;
    }

    struct limine_bootloader_info_response *info = bootloader_info_req.response;
    bi->bootloader_name = info != NULL && info->name != NULL ? info->name : "unknown";
    bi->bootloader_version = info != NULL && info->version != NULL ? info->version : "?";

    struct limine_executable_cmdline_response *cl = cmdline_req.response;
    bi->cmdline = cl != NULL && cl->cmdline != NULL ? cl->cmdline : "";

    struct limine_hhdm_response *hhdm = hhdm_req.response;
    if (hhdm == NULL) {
        *why = "no higher-half direct map offset from the bootloader";
        return false;
    }
    /* The HHDM must live in the canonical upper half. */
    if (hhdm->offset < 0xffff800000000000ull || (hhdm->offset & (PAGE_SIZE - 1)) != 0) {
        *why = "higher-half direct map offset is not a canonical, aligned upper-half address";
        return false;
    }
    bi->hhdm_offset = hhdm->offset;

    struct limine_executable_address_response *ka = kaddr_req.response;
    if (ka == NULL) {
        *why = "no kernel load address from the bootloader";
        return false;
    }
    if (ka->virtual_base != 0xffffffff80000000ull || (ka->physical_base & (PAGE_SIZE - 1)) != 0) {
        *why = "kernel loaded at an unexpected address";
        return false;
    }
    bi->kernel_phys_base = ka->physical_base;
    bi->kernel_virt_base = ka->virtual_base;

    if (!collect_memmap(bi, why)) {
        return false;
    }

    struct limine_rsdp_response *rsdp = rsdp_req.response;
    bi->rsdp = NULL;
    if (rsdp != NULL && rsdp->address != NULL) {
        /* Base revision 4 and later: an HHDM virtual address. */
        if ((uint64_t)(uintptr_t)rsdp->address < bi->hhdm_offset) {
            *why = "RSDP address is outside the higher-half direct map";
            return false;
        }
        bi->rsdp = rsdp->address;
    }

    collect_framebuffer(bi);
    collect_modules(bi);
    return true;
}
