#ifndef HYDROGEN_ARCH_X86_64_APIC_H
#define HYDROGEN_ARCH_X86_64_APIC_H

#include <stdint.h>

#define TIMER_HZ 100

/* Remap and mask the legacy 8259 PICs, enable the local APIC (xAPIC) and
 * start its timer at TIMER_HZ, calibrated with PIT channel 2. */
void apic_init(void);
void apic_eoi(void);

/* Timer ticks since apic_init (one every 1000/TIMER_HZ ms). */
uint64_t timer_ticks(void);
/* Sleep with interrupts enabled for at least `ms` milliseconds. */
void timer_sleep_ms(uint64_t ms);

/* Called on every tick after the counter is incremented (scheduler, H3). */
struct interrupt_frame;
extern struct interrupt_frame *(*timer_tick_hook)(struct interrupt_frame *frame);

#endif
