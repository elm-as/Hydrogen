/* Hydrogen kernel entry point.
 *
 * Boot order: serial first (so every later failure can be reported), then
 * the boot information is validated, then the framebuffer console starts. */

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/serial.h"
#include "boot/bootinfo.h"
#include "console/console.h"
#include "console/fb.h"
#include "lib/cmdline.h"
#include "lib/string.h"
#include "panic.h"

static struct boot_info boot;

void kmain(void);

static void banner(void)
{
    if (!boot.has_framebuffer) {
        return;
    }
    fb_init(&boot.framebuffer);
    /* Accent bar with the title; tools/test-fb.sh checks its colour. */
    fb_fill_rect(0, 0, boot.framebuffer.width, 36, FB_COLOR_ACCENT);
    fb_console_set_colors(0xFFFFFFu, FB_COLOR_ACCENT);
    fb_console_set_top(10);
    for (const char *t = " Hydrogen " HYDROGEN_VERSION; *t != '\0'; t++) {
        fb_console_putc(*t); /* title on screen only, serial has its banner */
    }
    fb_console_set_colors(FB_COLOR_FG, FB_COLOR_BG);
    fb_console_set_top(44);
}

static void print_memory_map(void)
{
    kprintf("[mem] %zu regions, %llu MiB usable\n", boot.region_count,
            (unsigned long long)(boot.usable_bytes >> 20));
    for (size_t i = 0; i < boot.region_count; i++) {
        const struct mem_region *r = &boot.regions[i];
        kprintf("[mem]   %016llx-%016llx %s\n", (unsigned long long)r->base,
                (unsigned long long)(r->base + r->length - 1), mem_type_name(r->type));
    }
}

/* Failure-path hooks, selected with hydrogen.test=<name> on the kernel
 * command line (see tools/test-h1.sh). They prove that failures are
 * reported, not just that the happy path works. */
static void run_boot_test_hook(void)
{
    const char *v;
    size_t n;

    if (!cmdline_get(boot.cmdline, "hydrogen.test", &v, &n)) {
        return;
    }
    if (str_eq_n(v, n, "panic")) {
        panic("test panic requested on the command line");
    }
    if (str_eq_n(v, n, "assert")) {
        volatile int one = 1;
        ASSERT(one == 2);
    }
}

void kmain(void)
{
    const char *why = NULL;

    serial_init();
    serial_write("\nHydrogen " HYDROGEN_VERSION " (x86-64, UEFI, Limine)\n");

    if (!bootinfo_collect(&boot, &why)) {
        serial_write("[boot] invalid boot information: ");
        serial_write(why);
        serial_write("\n[boot] HYDROGEN_BOOT_FAILED\n");
        cpu_halt_forever();
    }

    banner();
    kprintf("[boot] %s %s, kernel at %p (phys %p), HHDM at %p\n",
            boot.bootloader_name, boot.bootloader_version,
            (void *)boot.kernel_virt_base, (void *)boot.kernel_phys_base,
            (void *)boot.hhdm_offset);
    kprintf("[boot] command line: \"%s\"\n", boot.cmdline);
    if (boot.has_framebuffer) {
        kprintf("[fb] %ux%u, pitch %u, 32 bpp\n", boot.framebuffer.width,
                boot.framebuffer.height, boot.framebuffer.pitch);
    } else {
        kprintf("[fb] no usable framebuffer, serial only\n");
    }
    kprintf("[acpi] RSDP at %p\n", boot.rsdp);
    print_memory_map();

    run_boot_test_hook();

    kputs("[boot] HYDROGEN_BOOT_OK\n");
    cpu_halt_forever();
}
