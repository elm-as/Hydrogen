/* Hydrogen kernel entry point (milestone H0).
 *
 * H0 only proves the boot chain: UEFI firmware -> Limine -> this ELF64 kernel,
 * observed through COM1. Validating the rest of the boot information,
 * framebuffer output and panic facilities belong to H1. */

#include <stdbool.h>
#include <stdint.h>

#include <limine.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/serial.h"

#define HYDROGEN_LIMINE_BASE_REVISION 6

/* Limine scans the executable for requests between these two markers.
 * `used` and the dedicated sections keep the linker from dropping them;
 * `volatile` because the bootloader writes to them before we run. */
__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] =
    LIMINE_BASE_REVISION(HYDROGEN_LIMINE_BASE_REVISION);

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end[] = LIMINE_REQUESTS_END_MARKER;

void kmain(void);

void kmain(void)
{
    serial_init();

    serial_write("\nHydrogen " HYDROGEN_VERSION " (x86-64, UEFI, Limine)\n");
    serial_write("[boot] kernel entry reached, kmain at ");
    serial_write_hex64((uint64_t)(uintptr_t)&kmain);
    serial_write("\n");

    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
        serial_write("[boot] FATAL: bootloader does not support Limine base revision ");
        serial_write_u64(HYDROGEN_LIMINE_BASE_REVISION);
        serial_write("\n[boot] HYDROGEN_BOOT_FAILED\n");
        cpu_halt_forever();
    }

    serial_write("[boot] Limine base revision ");
    serial_write_u64(LIMINE_LOADED_BASE_REVISION(limine_base_revision));
    serial_write(" accepted\n");

    /* Stable marker for the automated smoke test (tools/test-boot.sh). */
    serial_write("[boot] HYDROGEN_BOOT_OK\n");
    serial_write("[boot] nothing else to do yet, halting\n");

    cpu_halt_forever();
}
