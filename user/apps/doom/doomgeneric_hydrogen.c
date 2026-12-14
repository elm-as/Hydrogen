/* DoomGeneric platform layer for Hydrogen (ADR 0013).
 *
 * Copyright (C) 2026 the Hydrogen authors.
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at
 * your option) any later version. It links with DoomGeneric (GPL-2.0 or
 * later), so /bin/doom as a whole is under GPL-3.0-or-later.
 *
 * A 640x400 window through the compositor, keys from window events,
 * time from uptime_ms. No sound. */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "doomgeneric.h"
#include "doomkeys.h"
#include "hy.h"
#include "wmclient.h"

#include <hydrogen/wm.h>

#define WAD_PATH "/usr/share/doom/freedoom1.wad"

static int win = -1;
static struct gfx_surface surf;
static uint16_t keyq[64];
static unsigned kq_read, kq_write;
static unsigned char pressed_as[256]; /* doom key sent when each code went down */
static int frames;

static unsigned char doom_key(const struct wm_key *k)
{
    switch (k->code) {
    case 0x1C: return KEY_ENTER;
    case 0x01: return KEY_ESCAPE;
    case 0x0F: return KEY_TAB;
    case 0x0E: return KEY_BACKSPACE;
    case 0xCB: return KEY_LEFTARROW;
    case 0xCD: return KEY_RIGHTARROW;
    case 0xC8: return KEY_UPARROW;
    case 0xD0: return KEY_DOWNARROW;
    case 0x1D: case 0x9D: return KEY_FIRE;
    case 0x39: return KEY_USE;
    case 0x2A: case 0x36: return KEY_RSHIFT;
    case 0x38: case 0xB8: return KEY_LALT;
    case 0x0C: return KEY_MINUS;
    case 0x0D: return KEY_EQUALS;
    default: break;
    }
    if (k->code >= 0x3B && k->code <= 0x44) {
        return (unsigned char)(0x80 + k->code); /* F1..F10 */
    }
    if (k->code >= 0x02 && k->code <= 0x0B) {
        /* top row by position, so weapons work on AZERTY too */
        return (unsigned char)(k->code == 0x0B ? '0' : '1' + k->code - 0x02);
    }
    unsigned c = k->ch;
    if (c >= 'A' && c <= 'Z') {
        c += 'a' - 'A';
    }
    return c < 0x80 ? (unsigned char)c : 0;
}

static void push_key(int down, unsigned char key)
{
    if (key == 0 || kq_write - kq_read >= 64) {
        return;
    }
    keyq[kq_write++ % 64] = (uint16_t)(down << 8 | key);
}

static void pump(void)
{
    for (;;) {
        uint8_t buf[HY_CHAN_MSG_MAX];
        struct hy_msg m = { .data = buf, .len = sizeof buf, .fd = -1 };
        long r = hy_chan_recv(win, &m, HY_NONBLOCK);
        if (r == -HY_EAGAIN) {
            return;
        }
        if (r <= 0) {
            hy_printf("[doom] compositor gone, quitting\n");
            exit(0);
        }
        uint32_t type = r >= 4 ? *(uint32_t *)(void *)buf : 0;
        if (type == WM_CLOSE) {
            hy_printf("[doom] window closed\n");
            exit(0);
        }
        if (type == WM_KEY && r >= (long)sizeof(struct wm_key)) {
            const struct wm_key *k = (const void *)buf;
            unsigned code = k->code & 0xFF;
            if (k->down) {
                pressed_as[code] = doom_key(k);
                push_key(1, pressed_as[code]);
            } else {
                push_key(0, pressed_as[code] != 0 ? pressed_as[code] : doom_key(k));
                pressed_as[code] = 0;
            }
        }
    }
}

void DG_Init(void)
{
    win = wm_open(DOOMGENERIC_RESX, DOOMGENERIC_RESY, "DOOM", &surf);
    if (win < 0) {
        hy_printf("doom: no compositor (error %d)\n", -win);
        exit(1);
    }
}

void DG_DrawFrame(void)
{
    for (int y = 0; y < DOOMGENERIC_RESY; y++) {
        const uint32_t *src = DG_ScreenBuffer + y * DOOMGENERIC_RESX;
        uint32_t *dst = surf.px + (size_t)y * surf.stride;
        for (int x = 0; x < DOOMGENERIC_RESX; x++) {
            dst[x] = src[x] | 0xFF000000u;
        }
    }
    wm_damage(win);
    if (++frames == 1 || frames % 200 == 0) {
        hy_printf("[doom] frame %d\n", frames);
    }
    pump();
}

void DG_SleepMs(uint32_t ms) { hy_sleep_ms(ms); }
uint32_t DG_GetTicksMs(void) { return (uint32_t)hy_uptime_ms(); }

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (kq_read == kq_write) {
        pump();
    }
    if (kq_read == kq_write) {
        return 0;
    }
    uint16_t v = keyq[kq_read++ % 64];
    *pressed = v >> 8;
    *key = (unsigned char)v;
    return 1;
}

void DG_SetWindowTitle(const char *title) { (void)title; }

int main(int argc, char **argv)
{
    static char *args[16];
    int n = 0;
    for (; n < argc && n < 12; n++) {
        args[n] = argv[n];
    }
    int has_iwad = 0;
    for (int i = 1; i < n; i++) {
        has_iwad |= strcmp(args[i], "-iwad") == 0;
    }
    if (!has_iwad) {
        args[n++] = "-iwad";
        args[n++] = WAD_PATH;
    }
    args[n] = NULL;
    /* Settings and saved games go to the disk when there is one. */
    if (chdir("/data") != 0) {
        hy_printf("[doom] no /data, settings will not be kept\n");
    }
    hy_printf("[doom] starting\n");
    doomgeneric_Create(n, args);
    hy_printf("[doom] ready\n");
    for (;;) {
        doomgeneric_Tick();
    }
}
