#include "arch/x86_64/apic.h"

#include <stdbool.h>

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/io.h"
#include "console/console.h"
#include "mm/vmm.h"
#include "panic.h"

/* Local APIC registers (byte offsets). */
#define LAPIC_ID          0x020
#define LAPIC_EOI         0x0B0
#define LAPIC_SVR         0x0F0
#define LAPIC_LVT_TIMER   0x320
#define LAPIC_TIMER_INIT  0x380
#define LAPIC_TIMER_CUR   0x390
#define LAPIC_TIMER_DIV   0x3E0

#define SVR_ENABLE        0x100
#define LVT_MASKED        0x10000
#define LVT_PERIODIC      0x20000
#define DIV_BY_16         0x3

#define APIC_BASE_ENABLE  (1ull << 11)

/* PIT: 1.193182 MHz input clock. */
#define PIT_HZ            1193182u
#define PIT_CH2_DATA      0x42
#define PIT_COMMAND       0x43
#define PIT_GATE_PORT     0x61

static volatile uint32_t *lapic;
static volatile uint64_t ticks;

struct interrupt_frame *(*timer_tick_hook)(struct interrupt_frame *frame);

static uint32_t lapic_read(uint32_t reg) { return lapic[reg / 4]; }
static void lapic_write(uint32_t reg, uint32_t v) { lapic[reg / 4] = v; }

void apic_eoi(void)
{
    lapic_write(LAPIC_EOI, 0);
}

static void pic_disable(void)
{
    /* Remap the 8259s to vectors 32-47 (so a stray IRQ cannot look like a
     * CPU exception), then mask every line. */
    outb(0x20, 0x11); outb(0xA0, 0x11);   /* ICW1: init, ICW4 needed */
    outb(0x21, 0x20); outb(0xA1, 0x28);   /* ICW2: vector offsets */
    outb(0x21, 0x04); outb(0xA1, 0x02);   /* ICW3: cascade on IRQ2 */
    outb(0x21, 0x01); outb(0xA1, 0x01);   /* ICW4: 8086 mode */
    outb(0x21, 0xFF); outb(0xA1, 0xFF);   /* mask all */
}

/* Count LAPIC timer decrements during `ms` milliseconds measured by PIT
 * channel 2 in one-shot mode, polled through port 0x61 bit 5. */
static uint32_t calibrate(uint32_t ms)
{
    uint32_t pit_count = PIT_HZ * ms / 1000;

    uint8_t gate = inb(PIT_GATE_PORT);
    outb(PIT_GATE_PORT, (uint8_t)((gate & ~0x02) | 0x01)); /* gate on, speaker off */
    outb(PIT_COMMAND, 0xB0);                               /* ch2, lo/hi, mode 0 */
    outb(PIT_CH2_DATA, (uint8_t)(pit_count & 0xFF));
    outb(PIT_CH2_DATA, (uint8_t)(pit_count >> 8));

    /* Restart the count by toggling the gate. */
    gate = inb(PIT_GATE_PORT);
    outb(PIT_GATE_PORT, (uint8_t)(gate & ~0x01));
    outb(PIT_GATE_PORT, (uint8_t)(gate | 0x01));

    lapic_write(LAPIC_TIMER_DIV, DIV_BY_16);
    lapic_write(LAPIC_TIMER_INIT, 0xFFFFFFFFu);

    uint64_t spins = 0;
    while (!(inb(PIT_GATE_PORT) & 0x20)) {
        if (++spins > 100000000ull) {
            panic("apic: PIT channel 2 never finished counting");
        }
    }
    uint32_t elapsed = 0xFFFFFFFFu - lapic_read(LAPIC_TIMER_CUR);
    lapic_write(LAPIC_TIMER_INIT, 0);
    return elapsed;
}

static struct interrupt_frame *on_timer(struct interrupt_frame *f)
{
    ticks++;
    apic_eoi();
    if (timer_tick_hook != NULL) {
        return timer_tick_hook(f);
    }
    return f;
}

void apic_init(void)
{
    pic_disable();

    uint64_t base_msr = rdmsr(MSR_APIC_BASE);
    uint64_t phys = base_msr & 0x000FFFFFFFFFF000ull;
    wrmsr(MSR_APIC_BASE, base_msr | APIC_BASE_ENABLE);
    lapic = vmm_map_mmio(phys, 4096);

    lapic_write(LAPIC_SVR, SVR_ENABLE | VECTOR_SPURIOUS);
    lapic_write(LAPIC_LVT_TIMER, LVT_MASKED);

    uint32_t per_10ms = calibrate(10);
    if (per_10ms == 0) {
        panic("apic: timer calibration measured zero ticks");
    }
    uint32_t initial = per_10ms * 100 / TIMER_HZ;

    idt_set_handler(VECTOR_TIMER, on_timer);
    lapic_write(LAPIC_TIMER_DIV, DIV_BY_16);
    lapic_write(LAPIC_LVT_TIMER, VECTOR_TIMER | LVT_PERIODIC);
    lapic_write(LAPIC_TIMER_INIT, initial);

    kprintf("[apic] local APIC %u at %p, timer %u Hz (%u counts/tick, div 16)\n",
            lapic_read(LAPIC_ID) >> 24, (void *)phys, TIMER_HZ, initial);
}

uint64_t timer_ticks(void)
{
    return ticks;
}

void timer_sleep_ms(uint64_t ms)
{
    uint64_t target = ticks + (ms * TIMER_HZ + 999) / 1000;
    while (ticks < target) {
        cpu_wait_for_interrupt();
    }
}
