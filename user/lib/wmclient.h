/* Client side of the window protocol (ADR 0011). */
#ifndef HYDROGEN_WMCLIENT_H
#define HYDROGEN_WMCLIENT_H

#include "gfx.h"

/* Connect to the compositor and get a window of w x h pixels. Returns the
 * channel fd (>= 0) and fills *surface, or a negative error. */
int wm_open(int w, int h, const char *title, struct gfx_surface *surface);
/* Tell the compositor that a new frame is ready. */
void wm_damage(int chan);

#endif
