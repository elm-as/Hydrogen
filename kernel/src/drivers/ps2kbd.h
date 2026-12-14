#ifndef HYDROGEN_DRIVERS_PS2KBD_H
#define HYDROGEN_DRIVERS_PS2KBD_H

#include <stdbool.h>

/* Start the PS/2 keyboard (needs ioapic_init). AZERTY unless us_layout. */
void ps2kbd_init(bool us_layout);

#endif
