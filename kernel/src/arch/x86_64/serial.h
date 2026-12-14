#ifndef HYDROGEN_ARCH_X86_64_SERIAL_H
#define HYDROGEN_ARCH_X86_64_SERIAL_H

#include <stdbool.h>
#include <stdint.h>

/* 16550 UART on COM1 (I/O port 0x3F8), 115200 baud, 8N1, polled.
 *
 * serial_init() returns false when the loopback self-test fails, which is how
 * a missing or broken UART is detected. In that case every write is dropped
 * instead of spinning forever on a transmitter that will never be ready. */
bool serial_init(void);
bool serial_present(void);
void serial_putc(char c);
void serial_write(const char *s);
void serial_write_u64(uint64_t value);
void serial_write_hex64(uint64_t value);

#endif
