/* Input event queue and PS/2 mouse (ADR 0011). Keyboard and mouse
 * drivers push events here from interrupt context; the process that owns
 * the screen reads them with input_read. */

#include "drivers/input.h"

#include "arch/x86_64/apic.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/io.h"
#include "arch/x86_64/ioapic.h"
#include "arch/x86_64/cpu.h"
#include "console/console.h"

#define QUEUE_LEN 256
#define KBD_DATA   0x60
#define KBD_STATUS 0x64
#define MOUSE_VECTOR 0x2C

static struct hy_input_event queue[QUEUE_LEN];
static uint32_t head, count;
static int owner_pid; /* 0: input goes to the text console */

void input_set_owner(int pid)
{
    owner_pid = pid;
    head = count = 0;
}

int input_owner(void)
{
    return owner_pid;
}

void input_push(const struct hy_input_event *ev)
{
    if (owner_pid == 0) {
        return;
    }
    struct hy_input_event e = *ev;
    e.time_ms = timer_ticks() * (1000 / TIMER_HZ);
    if (count == QUEUE_LEN) {
        head = (head + 1) % QUEUE_LEN; /* drop the oldest */
        count--;
    }
    queue[(head + count) % QUEUE_LEN] = e;
    count++;
}

size_t input_pending(void)
{
    return count;
}

size_t input_pop(struct hy_input_event *out, size_t max)
{
    size_t n = 0;
    while (n < max && count > 0) {
        out[n++] = queue[head];
        head = (head + 1) % QUEUE_LEN;
        count--;
    }
    return n;
}

/* ---- PS/2 mouse ----------------------------------------------------- */

static uint8_t packet[3];
static int packet_len;
static uint8_t buttons;

static void wait_write(void)
{
    for (int i = 0; i < 100000 && (inb(KBD_STATUS) & 2); i++) {
    }
}

static bool wait_read(void)
{
    for (int i = 0; i < 100000; i++) {
        if (inb(KBD_STATUS) & 1) {
            return true;
        }
    }
    return false;
}

static uint8_t mouse_command(uint8_t cmd)
{
    wait_write();
    outb(KBD_STATUS, 0xD4);
    wait_write();
    outb(KBD_DATA, cmd);
    return wait_read() ? inb(KBD_DATA) : 0;
}

static struct interrupt_frame *on_mouse(struct interrupt_frame *f)
{
    while ((inb(KBD_STATUS) & 0x21) == 0x21) {
        uint8_t b = inb(KBD_DATA);
        if (packet_len == 0 && !(b & 0x08)) {
            continue; /* out of sync: wait for a first byte */
        }
        packet[packet_len++] = b;
        if (packet_len < 3) {
            continue;
        }
        packet_len = 0;
        int dx = packet[1] - ((packet[0] << 4) & 0x100);
        int dy = packet[2] - ((packet[0] << 3) & 0x100);
        if (dx != 0 || dy != 0) {
            struct hy_input_event e = { .type = HY_EV_MOUSE_MOVE, .dx = dx, .dy = -dy };
            input_push(&e);
        }
        uint8_t now = packet[0] & 7;
        static const uint8_t map[3] = { HY_BUTTON_LEFT, HY_BUTTON_RIGHT, HY_BUTTON_MIDDLE };
        for (int i = 0; i < 3; i++) {
            uint8_t bit = (uint8_t)(1 << i);
            if ((now ^ buttons) & bit) {
                struct hy_input_event e = {
                    .type = (now & bit) ? HY_EV_BUTTON_DOWN : HY_EV_BUTTON_UP,
                    .code = map[i],
                };
                input_push(&e);
            }
        }
        buttons = now;
    }
    apic_eoi();
    return f;
}

static bool mouse_setup(void)
{
    wait_write();
    outb(KBD_STATUS, 0xA8); /* enable the auxiliary port */
    wait_write();
    outb(KBD_STATUS, 0x20);
    if (!wait_read()) {
        kprintf("[mouse] controller does not answer\n");
        return false;
    }
    uint8_t config = inb(KBD_DATA);
    config |= 0x02;           /* IRQ 12 on */
    config &= (uint8_t)~0x20; /* mouse clock on */
    wait_write();
    outb(KBD_STATUS, 0x60);
    wait_write();
    outb(KBD_DATA, config);

    uint8_t a1 = mouse_command(0xF6); /* defaults */
    uint8_t a2 = mouse_command(0xF4); /* enable reporting */
    if (a1 != 0xFA || a2 != 0xFA) {
        kprintf("[mouse] no PS/2 mouse (answers %02x %02x)\n", a1, a2);
        return false;
    }
    while (inb(KBD_STATUS) & 1) {
        (void)inb(KBD_DATA); /* drop leftovers before IRQs start */
    }
    return true;
}

void mouse_init(void)
{
    /* Polled setup: the keyboard handler must not eat the answers. */
    uint64_t flags = cpu_save_flags_cli();
    bool ok = mouse_setup();
    cpu_restore_flags(flags);
    if (!ok) {
        return;
    }
    idt_set_handler(MOUSE_VECTOR, on_mouse);
    if (!ioapic_route_isa(12, MOUSE_VECTOR)) {
        kprintf("[mouse] cannot route IRQ 12\n");
        return;
    }
    kprintf("[mouse] PS/2 mouse on IRQ 12\n");
}
