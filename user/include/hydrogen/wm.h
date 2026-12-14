/* Window protocol between the compositor and its clients (ADR 0011).
 * Messages travel on a channel obtained with service_connect("compositor").
 * Every message starts with a uint32_t type. */
#ifndef HYDROGEN_WM_H
#define HYDROGEN_WM_H

#include <stdint.h>

#define WM_SERVICE "compositor"
#define WM_TITLE_MAX 32
#define WM_MAX_W 1024
#define WM_MAX_H 700

/* Client -> compositor. */
#define WM_CREATE 1  /* struct wm_create; answer WM_CREATED carrying the shm fd */
#define WM_DAMAGE 2  /* the client drew a new frame */

/* Compositor -> client. */
#define WM_CREATED 100 /* struct wm_created, shm fd attached */
#define WM_KEY     101 /* struct wm_key, focused window only */
#define WM_MOUSE   102 /* struct wm_mouse, window-relative */
#define WM_CLOSE   103 /* the user asked to close the window */

struct wm_create {
    uint32_t type;
    uint32_t width, height;
    char title[WM_TITLE_MAX];
};

struct wm_created {
    uint32_t type;
    uint32_t width, height, stride; /* stride in pixels */
};

struct wm_key {
    uint32_t type;
    uint32_t down, code, ch, mods;
};

struct wm_mouse {
    uint32_t type;
    uint32_t event; /* HY_EV_MOUSE_MOVE, HY_EV_BUTTON_DOWN/UP */
    int32_t x, y;
    uint32_t button;
};

#endif
