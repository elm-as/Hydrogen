/* DOOM sound effects on Hydrogen (ADR 0014).
 *
 * Copyright (C) 2026 the Hydrogen authors. GPL-3.0-or-later, like the
 * rest of /bin/doom (see doomgeneric_hydrogen.c).
 *
 * A 16-channel mixer: sound lumps (DMX format, 8-bit unsigned PCM, most
 * at 11025 Hz) are resampled to 48 kHz, panned, summed and written to
 * the sound card a little ahead of real time. No music: DOOM music is
 * MUS data for an FM synthesizer, which Hydrogen does not have yet. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "doomtype.h"
#include "hy.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

#define RATE 48000
#define CHANNELS 16
#define LEAD_MS 90     /* how far ahead of real time the mix is kept */
#define MAX_CHUNK 2048 /* frames mixed per call at most */

struct channel {
    const uint8_t *data; /* NULL: free */
    uint32_t len;        /* samples */
    uint32_t pos;        /* 16.16 fixed point */
    uint32_t step;       /* 16.16: lump rate / 48000 */
    int left, right;     /* 0..255 */
};

static struct channel chans[CHANNELS];
static boolean sfx_prefix, sound_ok;
static uint64_t start_ms, frames_written;
static int16_t mixbuf[MAX_CHUNK * 2];

static void lump_name(sfxinfo_t *sfx, char *buf, size_t n)
{
    if (sfx->link != NULL) {
        sfx = sfx->link;
    }
    snprintf(buf, n, sfx_prefix ? "ds%s" : "%s", sfx->name);
}

static boolean snd_init(boolean use_sfx_prefix)
{
    sfx_prefix = use_sfx_prefix;
    /* An empty write tells whether there is a sound card. */
    if (hy_audio_write(NULL, 0) < 0) {
        hy_printf("[doom] no sound card, playing silent\n");
        return false;
    }
    memset(chans, 0, sizeof chans);
    start_ms = hy_uptime_ms();
    frames_written = 0;
    sound_ok = true;
    hy_printf("[doom] sound effects on, %d channels at %d Hz\n", CHANNELS, RATE);
    return true;
}

static void snd_shutdown(void)
{
    sound_ok = false;
}

static int snd_lump(sfxinfo_t *sfx)
{
    char name[16];
    lump_name(sfx, name, sizeof name);
    return W_GetNumForName(name);
}

static void set_params(struct channel *c, int vol, int sep)
{
    if (vol < 0) {
        vol = 0;
    }
    if (vol > 127) {
        vol = 127;
    }
    c->left = ((254 - sep) * vol) / 127;
    c->right = (sep * vol) / 127;
}

static void snd_params(int ch, int vol, int sep)
{
    if (ch >= 0 && ch < CHANNELS) {
        set_params(&chans[ch], vol, sep);
    }
}

static int snd_start(sfxinfo_t *sfx, int ch, int vol, int sep)
{
    if (!sound_ok || ch < 0 || ch >= CHANNELS) {
        return -1;
    }
    int lump = sfx->lumpnum >= 0 ? sfx->lumpnum : snd_lump(sfx);
    const uint8_t *d = W_CacheLumpNum(lump, PU_STATIC);
    int size = W_LumpLength(lump);
    /* DMX header: format 3, rate, sample count (with 16 pad bytes on
     * each side of the samples). */
    if (size < 8 || d[0] != 3 || d[1] != 0) {
        return -1;
    }
    uint32_t rate = (uint32_t)(d[2] | d[3] << 8);
    uint32_t count = (uint32_t)(d[4] | d[5] << 8 | d[6] << 16 | (uint32_t)d[7] << 24);
    if (count <= 32 || count > (uint32_t)size - 8 || rate == 0) {
        return -1;
    }
    struct channel *c = &chans[ch];
    c->data = d + 8 + 16;
    c->len = count - 32;
    c->pos = 0;
    c->step = (uint32_t)(((uint64_t)rate << 16) / RATE);
    set_params(c, vol, sep);
    return ch;
}

static void snd_stop(int ch)
{
    if (ch >= 0 && ch < CHANNELS) {
        chans[ch].data = NULL;
    }
}

static boolean snd_playing(int ch)
{
    return ch >= 0 && ch < CHANNELS && chans[ch].data != NULL;
}

static void mix(int frames)
{
    for (int i = 0; i < frames; i++) {
        int l = 0, r = 0;
        for (int k = 0; k < CHANNELS; k++) {
            struct channel *c = &chans[k];
            if (c->data == NULL) {
                continue;
            }
            uint32_t idx = c->pos >> 16;
            if (idx >= c->len) {
                c->data = NULL;
                continue;
            }
            int s = ((int)c->data[idx] - 128) << 8;
            l += s * c->left / 255;
            r += s * c->right / 255;
            c->pos += c->step;
        }
        mixbuf[2 * i] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        mixbuf[2 * i + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
}

/* Called every game tic: top up the mix to LEAD_MS ahead of now. */
static void snd_update(void)
{
    if (!sound_ok) {
        return;
    }
    uint64_t now = (hy_uptime_ms() - start_ms) * (RATE / 1000);
    uint64_t target = now + LEAD_MS * (RATE / 1000);
    if (frames_written < now) {
        frames_written = now; /* fell behind (a stall): skip ahead */
    }
    while (frames_written < target) {
        uint64_t want = target - frames_written;
        int n = want > MAX_CHUNK ? MAX_CHUNK : (int)want;
        mix(n);
        const char *p = (const char *)mixbuf;
        long left = n * 4;
        while (left > 0) {
            long w = hy_audio_write(p, (size_t)left);
            if (w <= 0) {
                return;
            }
            p += w;
            left -= w;
        }
        frames_written += (uint64_t)n;
    }
}

static void snd_cache(sfxinfo_t *sounds, int num)
{
    (void)sounds;
    (void)num;
}

static snddevice_t sound_devices[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
                                       SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32 };

sound_module_t DG_sound_module = {
    sound_devices,
    (int)(sizeof sound_devices / sizeof sound_devices[0]),
    snd_init,
    snd_shutdown,
    snd_lump,
    snd_update,
    snd_params,
    snd_start,
    snd_stop,
    snd_playing,
    snd_cache,
};

/* ---- No music yet ---------------------------------------------------- */

static boolean mus_init(void) { return false; }
static void mus_void(void) {}
static void mus_volume(int v) { (void)v; }
static void *mus_register(void *data, int len) { (void)data; (void)len; return NULL; }
static void mus_unregister(void *h) { (void)h; }
static void mus_play(void *h, boolean loop) { (void)h; (void)loop; }
static boolean mus_playing(void) { return false; }

music_module_t DG_music_module = {
    NULL, 0, mus_init, mus_void, mus_volume, mus_void, mus_void,
    mus_register, mus_unregister, mus_play, mus_void, mus_playing, NULL,
};

void I_InitTimidityConfig(void) {}

/* Settings that m_config.c binds when sound is compiled in; Hydrogen has
 * no libsamplerate, the mixer resamples itself. */
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;
