#include "wmclient.h"

#include "hy.h"

#include <hydrogen/wm.h>

int wm_open(int w, int h, const char *title, struct gfx_surface *surface)
{
    long chan = hy_service_connect(WM_SERVICE);
    if (chan < 0) {
        return (int)chan;
    }
    struct wm_create c = { .type = WM_CREATE, .width = (uint32_t)w, .height = (uint32_t)h };
    for (int i = 0; i < WM_TITLE_MAX - 1 && title[i] != '\0'; i++) {
        c.title[i] = title[i];
    }
    long r = hy_chan_send((int)chan, &c, sizeof c, -1, 0);
    struct wm_created ok;
    struct hy_msg m = { .data = &ok, .len = sizeof ok, .fd = -1 };
    if (r >= 0) {
        r = hy_chan_recv((int)chan, &m, 0);
    }
    if (r < (long)sizeof ok || ok.type != WM_CREATED || m.fd < 0) {
        hy_close((int)chan);
        return r < 0 ? (int)r : -HY_EIO;
    }
    void *px = hy_shm_map(m.fd);
    hy_close(m.fd);
    if (px == NULL) {
        hy_close((int)chan);
        return -HY_ENOMEM;
    }
    *surface = (struct gfx_surface){ .px = px, .w = (int)ok.width, .h = (int)ok.height, .stride = (int)ok.stride };
    return (int)chan;
}

void wm_damage(int chan)
{
    uint32_t type = WM_DAMAGE;
    hy_chan_send(chan, &type, sizeof type, -1, HY_NONBLOCK);
}
