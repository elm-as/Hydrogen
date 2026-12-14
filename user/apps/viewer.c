/* Image viewer: shows a .himg file in a window, animated if it has
 * several frames. Usage: viewer [path] (default: the Apollo 17 photo). */

#include "gfx.h"
#include "himgload.h"
#include "hy.h"
#include "wmclient.h"

#include <hydrogen/wm.h>

#define DEFAULT_IMAGE "/usr/share/images/terre.himg"

static const char *basename_of(const char *p)
{
    const char *b = p;
    for (; *p != '\0'; p++) {
        if (*p == '/') {
            b = p + 1;
        }
    }
    return b;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : DEFAULT_IMAGE;
    struct himg_header hd;
    uint32_t *px;
    long r = himg_load(path, &hd, &px);
    if (r < 0) {
        hy_printf("viewer: %s: error %ld\n", path, -r);
        return 1;
    }
    int w = hd.width > WM_MAX_W ? WM_MAX_W : (int)hd.width;
    int h = hd.height > WM_MAX_H ? WM_MAX_H : (int)hd.height;
    if (w < 64) {
        w = 64;
    }
    if (h < 32) {
        h = 32;
    }
    struct gfx_surface s;
    int chan = wm_open(w, h, basename_of(path), &s);
    if (chan < 0) {
        hy_printf("viewer: no compositor (error %d)\n", -chan);
        return 1;
    }
    hy_printf("[viewer] %s: %ux%u, %u frame(s)\n", path, hd.width, hd.height, hd.frames);
    uint32_t frame = 0;
    for (;;) {
        gfx_fill(&s, 0, 0, s.w, s.h, GFX_RGB(0x10, 0x14, 0x1C));
        struct gfx_surface img = { px + (uint64_t)frame * hd.width * hd.height, (int)hd.width, (int)hd.height,
                                   (int)hd.width, 0, { 0, 0, 0, 0 } };
        gfx_blit(&s, (s.w - img.w) / 2, (s.h - img.h) / 2, &img, 1);
        wm_damage(chan);
        struct hy_pollfd pf = { chan, 0, 0 };
        hy_poll(&pf, 1, hd.frames > 1 ? (long)hd.delay_ms : -1);
        if (pf.revents) {
            uint8_t buf[HY_CHAN_MSG_MAX];
            struct hy_msg m = { .data = buf, .len = sizeof buf, .fd = -1 };
            long n = hy_chan_recv(chan, &m, HY_NONBLOCK);
            if (n == 0 || (n >= 4 && *(uint32_t *)(void *)buf == WM_CLOSE)) {
                return 0;
            }
        } else if (hd.frames > 1) {
            frame = (frame + 1) % hd.frames;
        }
    }
}
