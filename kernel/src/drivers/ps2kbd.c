/* PS/2 keyboard on ISA IRQ 1 through the I/O APIC (ADR 0010). The 8042
 * controller translates to scan code set 1. Layouts: French AZERTY
 * (default) and US QWERTY (kernel option hydrogen.kbd=us).
 *
 * The console font only has ASCII, so the accented letters of the AZERTY
 * number row give their base letter (é -> e, è -> e, ç -> c, à -> a,
 * ù -> u) until the console can draw them. Dead keys (^ and ¨) type '^'
 * and nothing. */

#include "drivers/ps2kbd.h"

#include "arch/x86_64/apic.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/io.h"
#include "arch/x86_64/ioapic.h"
#include "console/console.h"
#include "console/tty.h"
#include "drivers/input.h"

#define KBD_DATA   0x60
#define KBD_STATUS 0x64
#define KBD_VECTOR 0x21

#define SC_LSHIFT 0x2A
#define SC_RSHIFT 0x36
#define SC_CTRL   0x1D
#define SC_ALT    0x38 /* with the E0 prefix: AltGr */

/* Index = set 1 make code. 0 = no character. */
static const char fr_plain[0x58] = {
    [0x02] = '&', [0x03] = 'e', [0x04] = '"', [0x05] = '\'', [0x06] = '(', [0x07] = '-',
    [0x08] = 'e', [0x09] = '_', [0x0A] = 'c', [0x0B] = 'a', [0x0C] = ')', [0x0D] = '=',
    [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'a', [0x11] = 'z', [0x12] = 'e', [0x13] = 'r', [0x14] = 't', [0x15] = 'y',
    [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p', [0x1A] = '^', [0x1B] = '$',
    [0x1C] = '\n',
    [0x1E] = 'q', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g', [0x23] = 'h',
    [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = 'm', [0x28] = 'u', [0x2B] = '*',
    [0x2C] = 'w', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b', [0x31] = 'n',
    [0x32] = ',', [0x33] = ';', [0x34] = ':', [0x35] = '!', [0x37] = '*', [0x39] = ' ',
    [0x56] = '<',
};

static const char fr_shift[0x58] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5', [0x07] = '6',
    [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0', [0x0D] = '+',
    [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'A', [0x11] = 'Z', [0x12] = 'E', [0x13] = 'R', [0x14] = 'T', [0x15] = 'Y',
    [0x16] = 'U', [0x17] = 'I', [0x18] = 'O', [0x19] = 'P',
    [0x1C] = '\n',
    [0x1E] = 'Q', [0x1F] = 'S', [0x20] = 'D', [0x21] = 'F', [0x22] = 'G', [0x23] = 'H',
    [0x24] = 'J', [0x25] = 'K', [0x26] = 'L', [0x27] = 'M', [0x28] = '%',
    [0x2C] = 'W', [0x2D] = 'X', [0x2E] = 'C', [0x2F] = 'V', [0x30] = 'B', [0x31] = 'N',
    [0x32] = '?', [0x33] = '.', [0x34] = '/', [0x37] = '*', [0x39] = ' ', [0x56] = '>',
};

static const char fr_altgr[0x58] = {
    [0x03] = '~', [0x04] = '#', [0x05] = '{', [0x06] = '[', [0x07] = '|', [0x08] = '`',
    [0x09] = '\\', [0x0A] = '^', [0x0B] = '@', [0x0C] = ']', [0x0D] = '}',
};

static const char us_plain[0x58] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5', [0x07] = '6',
    [0x08] = '7', [0x09] = '8', [0x0A] = '9', [0x0B] = '0', [0x0C] = '-', [0x0D] = '=',
    [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't', [0x15] = 'y',
    [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p', [0x1A] = '[', [0x1B] = ']',
    [0x1C] = '\n',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g', [0x23] = 'h',
    [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = ';', [0x28] = '\'', [0x29] = '`',
    [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b', [0x31] = 'n',
    [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '/', [0x37] = '*', [0x39] = ' ',
};

static const char us_shift[0x58] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%', [0x07] = '^',
    [0x08] = '&', [0x09] = '*', [0x0A] = '(', [0x0B] = ')', [0x0C] = '_', [0x0D] = '+',
    [0x0E] = '\b', [0x0F] = '\t',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R', [0x14] = 'T', [0x15] = 'Y',
    [0x16] = 'U', [0x17] = 'I', [0x18] = 'O', [0x19] = 'P', [0x1A] = '{', [0x1B] = '}',
    [0x1C] = '\n',
    [0x1E] = 'A', [0x1F] = 'S', [0x20] = 'D', [0x21] = 'F', [0x22] = 'G', [0x23] = 'H',
    [0x24] = 'J', [0x25] = 'K', [0x26] = 'L', [0x27] = ':', [0x28] = '"', [0x29] = '~',
    [0x2B] = '|',
    [0x2C] = 'Z', [0x2D] = 'X', [0x2E] = 'C', [0x2F] = 'V', [0x30] = 'B', [0x31] = 'N',
    [0x32] = 'M', [0x33] = '<', [0x34] = '>', [0x35] = '?', [0x37] = '*', [0x39] = ' ',
};

static const char *plain = fr_plain;
static const char *shifted = fr_shift;
static const char *altgr = fr_altgr;
static bool shift_l, shift_r, ctrl, alt, alt_gr, prefix_e0;

static uint32_t modifiers(void)
{
    return ((shift_l || shift_r) ? HY_MOD_SHIFT : 0) | (ctrl ? HY_MOD_CTRL : 0) | (alt ? HY_MOD_ALT : 0) |
           (alt_gr ? HY_MOD_ALTGR : 0);
}

static char translate(uint8_t code)
{
    if (code >= 0x58) {
        return 0;
    }
    if (alt_gr && altgr != NULL) {
        return altgr[code];
    }
    return (shift_l || shift_r) ? shifted[code] : plain[code];
}

static struct interrupt_frame *on_key(struct interrupt_frame *f)
{
    /* Bit 5 of the status: the byte comes from the mouse, not for us. */
    while ((inb(KBD_STATUS) & 0x21) == 0x01) {
        uint8_t sc = inb(KBD_DATA);
        if (sc == 0xE0) {
            prefix_e0 = true;
            continue;
        }
        bool release = sc & 0x80;
        uint8_t code = sc & 0x7F;
        bool e0 = prefix_e0;
        prefix_e0 = false;

        if (code == SC_LSHIFT && !e0) {
            shift_l = !release;
        } else if (code == SC_RSHIFT && !e0) {
            shift_r = !release;
        } else if (code == SC_CTRL) {
            ctrl = !release;
        } else if (code == SC_ALT && e0) {
            alt_gr = !release;
        } else if (code == SC_ALT) {
            alt = !release;
        }

        if (input_owner() != 0) {
            /* A graphical program owns the screen: raw events (ADR 0011). */
            struct hy_input_event ev = {
                .type = release ? HY_EV_KEY_UP : HY_EV_KEY_DOWN,
                .code = (uint32_t)code | (e0 ? 0x80u : 0u),
                .ch = (uint32_t)(uint8_t)(e0 ? (code == 0x1C ? '\n' : 0) : translate(code)),
                .mods = modifiers(),
            };
            input_push(&ev);
            continue;
        }

        if (release || code == SC_LSHIFT || code == SC_RSHIFT || code == SC_CTRL || code == SC_ALT) {
            continue;
        }
        if (e0) {
            if (code == 0x1C) {
                tty_input('\n'); /* keypad Enter */
            }
            continue; /* arrows and other extended keys: later */
        }
        char c = translate(code);
        if (c != 0 && !ctrl) {
            tty_input(c);
        }
    }
    apic_eoi();
    return f;
}

void ps2kbd_init(bool us_layout)
{
    if (us_layout) {
        plain = us_plain;
        shifted = us_shift;
        altgr = NULL;
    }
    while (inb(KBD_STATUS) & 1) {
        (void)inb(KBD_DATA); /* drop keys pressed during boot */
    }
    /* Controller configuration: keyboard IRQ on, translation to set 1 on. */
    outb(KBD_STATUS, 0x20);
    while (!(inb(KBD_STATUS) & 1)) {
    }
    uint8_t config = inb(KBD_DATA);
    config |= 0x01 | 0x40;
    while (inb(KBD_STATUS) & 2) {
    }
    outb(KBD_STATUS, 0x60);
    while (inb(KBD_STATUS) & 2) {
    }
    outb(KBD_DATA, config);

    idt_set_handler(KBD_VECTOR, on_key);
    if (!ioapic_route_isa(1, KBD_VECTOR)) {
        kprintf("[kbd] cannot route IRQ 1, keyboard disabled\n");
        return;
    }
    kprintf("[kbd] PS/2 keyboard on IRQ 1, layout %s\n", us_layout ? "us" : "fr (AZERTY)");
}
