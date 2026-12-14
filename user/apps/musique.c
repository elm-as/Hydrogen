/* Plays "Au clair de la lune" with square waves through the sound card
 * (ADR 0014): 48 kHz, 16-bit, stereo. */
#include "hy.h"

#define RATE 48000

struct note {
    unsigned hz; /* 0: silence */
    unsigned ms;
};

/* C5 C5 C5 D5 E5 D5 / C5 E5 D5 D5 C5 */
static const struct note tune[] = {
    { 523, 400 }, { 523, 400 }, { 523, 400 }, { 587, 400 }, { 659, 800 }, { 587, 800 },
    { 523, 400 }, { 659, 400 }, { 587, 400 }, { 587, 400 }, { 523, 1200 },
};

static int16_t buf[2048]; /* 1024 stereo frames */

static int play(unsigned hz, unsigned ms)
{
    unsigned frames = RATE / 1000 * ms;
    unsigned gap = RATE / 1000 * 40; /* short silence at the end of each note */
    uint32_t phase = 0, step = hz == 0 ? 0 : (uint32_t)(((uint64_t)hz << 32) / RATE);
    unsigned done = 0;
    while (done < frames) {
        unsigned n = 0;
        for (; n < 1024 && done < frames; n++, done++) {
            int16_t v = 0;
            if (step != 0 && done < frames - gap) {
                v = (phase & 0x80000000u) ? 5000 : -5000;
            }
            phase += step;
            buf[2 * n] = buf[2 * n + 1] = v;
        }
        const char *p = (const char *)buf;
        size_t left = n * 4;
        while (left > 0) {
            long r = hy_audio_write(p, left);
            if (r < 0) {
                return (int)r;
            }
            p += r;
            left -= (size_t)r;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    hy_printf("[musique] Au clair de la lune\n");
    for (unsigned i = 0; i < sizeof tune / sizeof tune[0]; i++) {
        int r = play(tune[i].hz, tune[i].ms);
        if (r == -HY_ENODEV) {
            hy_printf("musique: pas de carte son\n");
            return 1;
        }
        if (r < 0) {
            hy_printf("musique: erreur %d\n", -r);
            return 1;
        }
    }
    hy_audio_write(NULL, 0);
    hy_sleep_ms(800); /* let the queued sound finish before exiting */
    hy_printf("[musique] done\n");
    return 0;
}
