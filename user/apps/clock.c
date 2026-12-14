/* Clock window: time since boot (Hydrogen has no real-time clock driver
 * yet), redrawn every second. */

#include "gfx.h"
#include "himgload.h"
#include "hy.h"
#include "wmclient.h"

#include <hydrogen/wm.h>

static void fmt2(char *p, unsigned v)
{
    p[0] = (char)('0' + v / 10 % 10);
    p[1] = (char)('0' + v % 10);
}

static void draw(struct gfx_surface *s)
{
    uint64_t sec = hy_uptime_ms() / 1000;
    char t[9] = "00:00:00";
    fmt2(t, (unsigned)(sec / 3600));
    fmt2(t + 3, (unsigned)(sec / 60 % 60));
    fmt2(t + 6, (unsigned)(sec % 60));
    gfx_gradient(s, 0, 0, s->w, s->h, GFX_RGB(0x1C, 0x24, 0x30), GFX_RGB(0x10, 0x14, 0x1C));
    gfx_text(s, (s->w - gfx_text_width(t, 4)) / 2, 30, t, GFX_RGB(0xF7, 0xC9, 0x48), 4);
    const char *sub = "depuis le demarrage";
    gfx_text(s, (s->w - gfx_text_width(sub, 1)) / 2, 82, sub, GFX_RGB(0x9A, 0xA8, 0xB8), 1);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    struct gfx_surface s;
    int chan = wm_open(280, 110, "Horloge", &s);
    if (chan < 0) {
        hy_printf("clock: no compositor (error %d)\n", -chan);
        return 1;
    }
    /* Draw off screen, then copy in one pass: the compositor may read the
     * window at any time, and a half-drawn frame would show. */
    struct gfx_surface off = { .px = page_alloc((uint64_t)s.w * s.h * 4), .w = s.w, .h = s.h, .stride = s.w };
    if (off.px == NULL) {
        return 1;
    }
    for (;;) {
        draw(&off);
        gfx_blit(&s, 0, 0, &off, 0);
        wm_damage(chan);
        struct hy_pollfd pf = { chan, 0, 0 };
        hy_poll(&pf, 1, (long)(1000 - hy_uptime_ms() % 1000));
        if (pf.revents) {
            uint8_t buf[HY_CHAN_MSG_MAX];
            struct hy_msg m = { .data = buf, .len = sizeof buf, .fd = -1 };
            long n = hy_chan_recv(chan, &m, HY_NONBLOCK);
            if (n == 0 || (n >= 4 && *(uint32_t *)(void *)buf == WM_CLOSE)) {
                return 0;
            }
        }
    }
}
