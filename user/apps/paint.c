/* Paint: draw with the mouse, pick a color, clear, save to
 * /data/dessin.himg (which viewer can open). The last drawing is loaded
 * again at start. */

#include "gfx.h"
#include "himgload.h"
#include "hy.h"
#include "wmclient.h"

#include <hydrogen/wm.h>

#define W 640
#define H 440
#define TOOL_H 40
#define CANVAS_H (H - TOOL_H)
#define SAVE_PATH "/data/dessin.himg"

static const uint32_t palette[] = {
    GFX_RGB(0x10, 0x10, 0x10), GFX_RGB(0xE0, 0x4F, 0x4F), GFX_RGB(0xF7, 0xC9, 0x48), GFX_RGB(0x4C, 0xB8, 0x5A),
    GFX_RGB(0x2E, 0xA8, 0xE0), GFX_RGB(0x8E, 0x5C, 0xD8), GFX_RGB(0xF2, 0xF5, 0xF8),
};
#define NCOLORS (int)(sizeof palette / sizeof palette[0])

static struct gfx_surface win, canvas;
static uint32_t color;
static int brush = 3;
static const char *status = "";

#define SWATCH_X(i) (8 + (i) * 30)
#define CLEAR_X 230
#define SAVE_X 330

static void draw_tools(void)
{
    gfx_fill(&win, 0, 0, W, TOOL_H, GFX_RGB(0x26, 0x30, 0x3C));
    for (int i = 0; i < NCOLORS; i++) {
        if (palette[i] == color) {
            gfx_round_rect(&win, SWATCH_X(i) - 2, 6, 28, 28, 6, GFX_RGB(0xFF, 0xFF, 0xFF));
        }
        gfx_round_rect(&win, SWATCH_X(i), 8, 24, 24, 5, palette[i]);
    }
    gfx_round_rect(&win, CLEAR_X, 8, 88, 24, 5, GFX_RGB(0x4A, 0x52, 0x5E));
    gfx_text(&win, CLEAR_X + 8, 12, "Effacer", GFX_RGB(0xF2, 0xF5, 0xF8), 1);
    gfx_round_rect(&win, SAVE_X, 8, 104, 24, 5, GFX_RGB(0x20, 0x7A, 0xB0));
    gfx_text(&win, SAVE_X + 8, 12, "Enregistrer", GFX_RGB(0xF2, 0xF5, 0xF8), 1);
    gfx_text(&win, 448, 16, status, GFX_RGB(0x9A, 0xA8, 0xB8), 1);
}

static void present(int chan)
{
    draw_tools();
    gfx_blit(&win, 0, TOOL_H, &canvas, 0);
    wm_damage(chan);
}

static void stroke(int x0, int y0, int x1, int y1)
{
    /* Disc stamps along the segment. */
    int dx = x1 - x0, dy = y1 - y0;
    int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    if (steps == 0) {
        steps = 1;
    }
    for (int i = 0; i <= steps; i++) {
        gfx_circle(&canvas, x0 + dx * i / steps, y0 + dy * i / steps, brush, color);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    int chan = wm_open(W, H, "Dessin", &win);
    if (chan < 0) {
        hy_printf("paint: no compositor (error %d)\n", -chan);
        return 1;
    }
    canvas = (struct gfx_surface){ page_alloc((uint64_t)W * CANVAS_H * 4), W, CANVAS_H, W, 0, { 0, 0, 0, 0 } };
    if (canvas.px == NULL) {
        return 1;
    }
    gfx_fill(&canvas, 0, 0, W, CANVAS_H, GFX_RGB(0xFF, 0xFF, 0xFF));
    struct himg_header hd;
    uint32_t *old;
    if (himg_load(SAVE_PATH, &hd, &old) == 0 && hd.width == W && hd.height == CANVAS_H) {
        struct gfx_surface o = { old, W, CANVAS_H, W, 0, { 0, 0, 0, 0 } };
        gfx_blit(&canvas, 0, 0, &o, 0);
        status = "dessin precedent charge";
    }
    color = palette[1];
    present(chan);

    int down = 0, lx = 0, ly = 0;
    for (;;) {
        uint8_t buf[HY_CHAN_MSG_MAX];
        struct hy_msg m = { .data = buf, .len = sizeof buf, .fd = -1 };
        long n = hy_chan_recv(chan, &m, 0);
        if (n <= 0) {
            return 0;
        }
        uint32_t type = *(uint32_t *)(void *)buf;
        if (type == WM_CLOSE) {
            return 0;
        }
        if (type != WM_MOUSE || n < (long)sizeof(struct wm_mouse)) {
            continue;
        }
        struct wm_mouse *ev = (struct wm_mouse *)(void *)buf;
        int x = ev->x, y = ev->y - TOOL_H;
        if (ev->event == HY_EV_BUTTON_DOWN) {
            if (ev->y < TOOL_H) {
                for (int i = 0; i < NCOLORS; i++) {
                    if (ev->x >= SWATCH_X(i) && ev->x < SWATCH_X(i) + 24) {
                        color = palette[i];
                    }
                }
                if (ev->x >= CLEAR_X && ev->x < CLEAR_X + 88) {
                    gfx_fill(&canvas, 0, 0, W, CANVAS_H, GFX_RGB(0xFF, 0xFF, 0xFF));
                    status = "";
                }
                if (ev->x >= SAVE_X && ev->x < SAVE_X + 104) {
                    long r = himg_save(SAVE_PATH, canvas.px, W, CANVAS_H);
                    status = r == 0 ? "enregistre dans /data" : "echec de l'enregistrement";
                    hy_printf("[paint] save %s: %ld\n", SAVE_PATH, r);
                }
            } else {
                down = 1;
                lx = x;
                ly = y;
                stroke(x, y, x, y);
            }
        } else if (ev->event == HY_EV_MOUSE_MOVE && down) {
            stroke(lx, ly, x, y);
            lx = x;
            ly = y;
        } else if (ev->event == HY_EV_BUTTON_UP) {
            down = 0;
        }
        present(chan);
    }
}
