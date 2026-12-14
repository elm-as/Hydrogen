/* Hydrogen kernel entry point.
 *
 * Boot order: serial (so every later failure can be reported), boot
 * information, framebuffer console, CPU tables, memory management, then the
 * interrupt controller and timer. Each stage is self-tested before the next
 * relies on it. */

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/apic.h"
#include "arch/x86_64/cpu.h"
#include "arch/x86_64/gdt.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/percpu.h"
#include "arch/x86_64/serial.h"
#include "boot/bootinfo.h"
#include "console/console.h"
#include "console/fb.h"
#include "console/logo.h"
#include "kmain.h"
#include "ktest.h"
#include "lib/cmdline.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "panic.h"
#include "proc/proc.h"
#include "arch/x86_64/ioapic.h"
#include "drivers/ac97.h"
#include "drivers/pci.h"
#include "drivers/ps2kbd.h"
#include "drivers/input.h"
#include "drivers/virtio_blk.h"
#include "fs/fat32.h"
#include "fs/tar.h"
#include "fs/vfs.h"

#define KERNEL_STACK_PAGES 16 /* 64 KiB */

static struct boot_info boot;
static uint64_t kernel_stack_top;

void kmain(void);
__attribute__((noreturn)) static void kmain_on_kernel_stack(void);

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

    /* Logo under the bar, centred, only when it fits on one line per row:
     * a narrow window gets the title bar alone rather than a broken logo. */
    uint32_t top = 44;
    uint32_t cols = fb_console_cols();
    if (cols >= LOGO_WIDTH) {
        uint32_t line_h = fb_console_cell_height();
        fb_console_set_colors(FB_COLOR_ACCENT, FB_COLOR_BG);
        fb_console_set_top(44);
        for (size_t r = 0; r < LOGO_ROWS; r++) {
            char line[LOGO_WIDTH + 1];
            logo_row(r, line);
            for (uint32_t i = 0; i < (cols - LOGO_WIDTH) / 2; i++) {
                fb_console_putc(' ');
            }
            for (const char *c = line; *c != '\0'; c++) {
                fb_console_putc(*c);
            }
            fb_console_putc('\n');
        }
        top = 44 + (LOGO_ROWS + 1) * line_h;
    }
    fb_console_set_colors(FB_COLOR_FG, FB_COLOR_BG);
    fb_console_set_top(top);
    kprintf("[fb] %ux%u, glyph scale %u, %u columns, text from y=%u%s\n",
            boot.framebuffer.width, boot.framebuffer.height, fb_console_scale(), cols, top,
            cols >= LOGO_WIDTH ? "" : ", logo skipped (window too narrow)");
}

/* Serial terminals are assumed to be at least 80 columns wide. */
static void serial_logo(void)
{
    serial_write("\n");
    for (size_t r = 0; r < LOGO_ROWS; r++) {
        char line[LOGO_WIDTH + 1];
        logo_row(r, line);
        serial_write("  ");
        serial_write(line);
        serial_write("\n");
    }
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

bool kernel_test_requested(const char *name)
{
    const char *v;
    size_t n;

    return cmdline_get(boot.cmdline, "hydrogen.test", &v, &n) && str_eq_n(v, n, name);
}

static volatile bool keep_recursing = true;

/* Eats 512+ bytes of stack per call until the guard page is hit. */
__attribute__((noinline)) static int recurse_forever(volatile int depth)
{
    volatile char pad[512];
    pad[0] = (char)depth;
    if (!keep_recursing) {
        return pad[0];
    }
    return recurse_forever(depth + 1) + pad[0];
}

/* Failure-path hooks, selected with hydrogen.test=<name> on the kernel
 * command line (see tools/test-panic.sh). Each must end in a panic that
 * names the fault; continuing past one means a protection did not work. */
static void run_fault_test_hooks(void)
{
    if (kernel_test_requested("panic")) {
        panic("test panic requested on the command line");
    }
    if (kernel_test_requested("assert")) {
        volatile int one = 1;
        ASSERT(one == 2);
    }
    if (kernel_test_requested("pagefault")) {
        *(volatile uint64_t *)(uintptr_t)0x1000 = 1; /* page never mapped */
    }
    if (kernel_test_requested("divzero")) {
        volatile int zero = 0;
        volatile int r = 10 / zero;
        (void)r;
    }
    if (kernel_test_requested("ud")) {
        __asm__ volatile("ud2");
    }
    if (kernel_test_requested("nx")) {
        /* Write a "ret" into writable data at run time, then jump to it:
         * the classic code-injection pattern NX must stop. (A constant
         * array would be moved to .rodata and test the wrong section.) */
        static uint8_t code[16];
        extern char __data_start[], __data_end[];
        ASSERT((char *)code >= __data_start && (char *)code < __data_end);
        ((volatile uint8_t *)code)[0] = 0xC3;
        ((void (*)(void))(uintptr_t)code)();
    }
    if (kernel_test_requested("wp")) {
        static const uint32_t read_only = 0x12345678;
        *(volatile uint32_t *)(uintptr_t)&read_only = 0; /* .rodata */
    }
    if (kernel_test_requested("stackoverflow")) {
        recurse_forever(0);
    }
    if (kernel_test_requested("doublefree")) {
        void *p = kmalloc(32);
        kfree(p);
        kfree(p);
    }
}

void kmain(void)
{
    const char *why = NULL;

    serial_init();
    serial_logo();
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

    gdt_init();
    idt_init();
    fpu_init();
    kprintf("[cpu] GDT, TSS and IDT loaded\n");

    pmm_init(&boot);
    vmm_init(&boot);

    /* Leave the bootloader's stack for one we own, with a guard page. */
    uint64_t stack_top = vmm_alloc_kernel_stack(KERNEL_STACK_PAGES);
    if (stack_top == 0) {
        panic("cannot allocate the kernel stack");
    }
    tss_set_kernel_stack(stack_top);
    kernel_stack_top = stack_top;
    __asm__ volatile(
        "movq %0, %%rsp\n\t"
        "xorl %%ebp, %%ebp\n\t"
        "call *%1\n\t"
        "ud2"
        :
        : "r"(stack_top), "r"(kmain_on_kernel_stack)
        : "memory");
    __builtin_unreachable();
}

/* "/boot/modules/ping.elf" -> "ping" */
static void program_name(const char *path, char *out, size_t size)
{
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/') {
            base = p + 1;
        }
    }
    size_t n = 0;
    while (base[n] != '\0' && base[n] != '.' && n + 1 < size) {
        out[n] = base[n];
        n++;
    }
    out[n] = '\0';
}

/* Start every boot module as a user process, then wait for all of them,
 * free what they used and check that nothing leaked. */
/* The initramfs at "/" (ADR 0009) and, when a VirtIO disk holds a FAT32
 * volume, that volume at "/data". */
static void mount_filesystems(void)
{
    struct filesystem *fs;
    bool root = false;
    for (size_t i = 0; i < boot.module_count; i++) {
        size_t n = strlen(boot.modules[i].path);
        if (n >= 13 && memcmp(boot.modules[i].path + n - 13, "initramfs.tar", 13) == 0) {
            const char *why = tarfs_create(boot.modules[i].data, boot.modules[i].size, &fs);
            if (why != NULL) {
                kprintf("[vfs] initramfs rejected: %s\n", why);
                break;
            }
            vfs_mount("/", fs);
            kprintf("[vfs] / : initramfs, %llu KiB\n",
                    (unsigned long long)(boot.modules[i].size >> 10));
            root = true;
            break;
        }
    }
    if (!root) {
        panic("no usable initramfs module");
    }

    pci_init();
    ac97_init();
    struct blockdev *disk = virtio_blk_init();
    if (disk == NULL) {
        kprintf("[vfs] no disk, /data not mounted\n");
        return;
    }
    const char *why = fat32_mount(disk, &fs);
    if (why != NULL) {
        kprintf("[vfs] %s not mounted: %s\n", disk->name, why);
        return;
    }
    vfs_mount("/data", fs);
    kprintf("[vfs] /data : FAT32 on %s, %u-byte clusters\n", disk->name, fat32_cluster_bytes(fs));
}

/* Read a whole file into a heap buffer (NUL-terminated). */
static char *load_file(const char *path, size_t *size)
{
    struct vnode *v;
    if (vfs_lookup(path, &v) != 0) {
        return NULL;
    }
    char *buf = v->type == HY_TYPE_FILE ? kmalloc(v->size + 1) : NULL;
    if (buf != NULL) {
        int64_t r = v->fs->ops->read(v, 0, buf, v->size);
        if (r != (int64_t)v->size) {
            kfree(buf);
            buf = NULL;
        } else {
            buf[v->size] = '\0';
            *size = v->size;
        }
    }
    vnode_put(v);
    return buf;
}

/* Start /bin/init (or hydrogen.init=<path>) as pid 1 (ADR 0010). */
static void start_init(void)
{
    char path[HY_PATH_MAX + 1] = "/bin/init";
    const char *v;
    size_t n;
    if (cmdline_get(boot.cmdline, "hydrogen.init", &v, &n) && n > 0 && n < sizeof path) {
        memcpy(path, v, n);
        path[n] = '\0';
    }
    size_t size;
    char *image = load_file(path, &size);
    if (image == NULL) {
        panic("cannot load init program %s", path);
    }
    char name[PROC_NAME_MAX];
    program_name(path, name, sizeof name);
    const char *argv[1] = { path };
    const char *why = NULL;
    int pid = process_spawn(name, image, size, argv, 1, 0, &why);
    kfree(image);
    if (pid != 1) {
        panic("cannot start init %s: %s", path, why);
    }
}

/* The boot thread frees exited processes. Each time only init is left, it
 * compares memory use with the first such moment (before init started
 * anything): any difference is a leak. The first comparison marks the end
 * of the boot programs and prints HYDROGEN_BOOT_OK. Pages the kernel heap
 * took to grow count as free frames: the heap keeps them for reuse (for
 * example after spawning a big program, whose ELF image it buffers), and a
 * real heap leak shows in the heap byte count. */
static void __attribute__((noreturn)) reaper_loop(void)
{
    bool was_idle = false, have_baseline = false, boot_ok = false;
    size_t base_frames = 0, base_heap = 0;
    for (;;) {
        process_reap();
        uint64_t flags = cpu_save_flags_cli();
        bool idle = process_count() == 1;
        cpu_restore_flags(flags);
        if (idle && !was_idle) {
            size_t frames = pmm_free_frames() + heap_pages();
            size_t heap = heap_used_bytes();
            if (!have_baseline) {
                base_frames = frames;
                base_heap = heap;
                have_baseline = true;
            } else {
                size_t lost_frames = base_frames > frames ? base_frames - frames : 0;
                size_t lost_heap = heap > base_heap ? heap - base_heap : 0;
                klog("[proc] only init left; leaked %zu frames, %zu heap bytes\n", lost_frames,
                        lost_heap);
                if (!boot_ok) {
                    ASSERT(lost_frames == 0 && lost_heap == 0);
                    kputs("[boot] HYDROGEN_BOOT_OK\n");
                    boot_ok = true;
                }
            }
        }
        was_idle = idle;
        cpu_wait_for_interrupt();
    }
}

static void kmain_on_kernel_stack(void)
{
    kprintf("[vmm] running on the kernel stack\n");
    heap_init();
    ktest_memory();

    apic_init();
    cpu_enable_interrupts();
    ktest_timer();

    run_fault_test_hooks();

    percpu_init();
    syscall_init();
    sched_init(kernel_stack_top);
    mount_filesystems();

    const char *v;
    size_t n;
    bool us = cmdline_get(boot.cmdline, "hydrogen.kbd", &v, &n) && str_eq_n(v, n, "us");
    if (ioapic_init(boot.rsdp)) {
        ps2kbd_init(us);
        mouse_init();
    }
    start_init();
    reaper_loop();
}
