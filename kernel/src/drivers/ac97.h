#ifndef HYDROGEN_DRIVERS_AC97_H
#define HYDROGEN_DRIVERS_AC97_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Intel AC'97 sound output (ADR 0014): 48 kHz, 16-bit, stereo. */

/* Find and start the device; false if there is none. */
bool ac97_init(void);
bool ac97_present(void);

/* Queue PCM bytes; returns how many were accepted (0 when the ring is
 * full). len 0 pads the current buffer with silence and queues it. */
size_t ac97_write(const void *data, size_t len);

#endif
