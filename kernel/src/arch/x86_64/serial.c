#include "serial.h"
#include "io.h"

#define COM1 0x3F8

/* 16550 register offsets from the base port. */
#define UART_DATA        0 /* RBR/THR, or DLL when DLAB = 1 */
#define UART_IER         1 /* interrupt enable, or DLM when DLAB = 1 */
#define UART_FCR         2
#define UART_LCR         3
#define UART_MCR         4
#define UART_LSR         5

#define LCR_DLAB         0x80
#define LCR_8N1          0x03
#define FCR_ENABLE_CLEAR 0xC7 /* enable FIFOs, clear both, 14-byte threshold */
#define MCR_LOOPBACK     0x1E /* loopback + OUT1 + OUT2 + RTS */
#define MCR_NORMAL       0x0F /* DTR + RTS + OUT1 + OUT2 */
#define LSR_THR_EMPTY    0x20

#define LOOPBACK_PROBE   0xAE

/* Bound the wait on the transmitter so a wedged UART cannot hang the kernel. */
#define TX_SPIN_LIMIT    100000u

static bool uart_ok;

bool serial_init(void)
{
    outb(COM1 + UART_IER, 0x00);
    outb(COM1 + UART_LCR, LCR_DLAB);
    outb(COM1 + UART_DATA, 0x01); /* divisor 1 -> 115200 baud */
    outb(COM1 + UART_IER, 0x00);
    outb(COM1 + UART_LCR, LCR_8N1);
    outb(COM1 + UART_FCR, FCR_ENABLE_CLEAR);

    outb(COM1 + UART_MCR, MCR_LOOPBACK);
    outb(COM1 + UART_DATA, LOOPBACK_PROBE);
    if (inb(COM1 + UART_DATA) != LOOPBACK_PROBE) {
        uart_ok = false;
        return false;
    }

    outb(COM1 + UART_MCR, MCR_NORMAL);
    uart_ok = true;
    return true;
}

bool serial_present(void)
{
    return uart_ok;
}

static void put_raw(char c)
{
    for (unsigned spins = 0; spins < TX_SPIN_LIMIT; spins++) {
        if (inb(COM1 + UART_LSR) & LSR_THR_EMPTY) {
            outb(COM1 + UART_DATA, (uint8_t)c);
            return;
        }
    }
    /* Transmitter never became ready: stop using the port. */
    uart_ok = false;
}

void serial_putc(char c)
{
    if (!uart_ok) {
        return;
    }
    if (c == '\n') {
        put_raw('\r');
    }
    put_raw(c);
}

void serial_write(const char *s)
{
    while (*s != '\0') {
        serial_putc(*s++);
    }
}

void serial_write_u64(uint64_t value)
{
    char digits[20];
    int n = 0;

    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);

    while (n > 0) {
        serial_putc(digits[--n]);
    }
}

void serial_write_hex64(uint64_t value)
{
    static const char hex[] = "0123456789abcdef";

    serial_write("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        serial_putc(hex[(value >> shift) & 0xF]);
    }
}
