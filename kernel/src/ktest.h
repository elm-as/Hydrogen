#ifndef HYDROGEN_KTEST_H
#define HYDROGEN_KTEST_H

/* In-kernel self tests, run on every boot after the subsystems they test.
 * Each prints "[ktest] <name>: PASS"; any failure panics with the reason,
 * so a broken kernel never reaches HYDROGEN_BOOT_OK. */
void ktest_memory(void);
void ktest_timer(void);

#endif
