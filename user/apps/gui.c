/* Hydrogen compositor (ADR 0011). Owns the screen and the input queue,
 * hands out window surfaces in shared memory, draws the desktop and
 * routes keyboard and mouse events. Start it with `gui`; leave with
 * Ctrl+Alt+Backspace or the "Quitter" button. */

#include "gfx.h"
#include "hy.h"

#include <hydrogen/wm.h>

#define MAX_WIN  8
#define TITLE_H  26
#define BAR_H    40
#define CLOSE_SZ 18

struct window {
    int used;
    int chan;
    uint32_t *px; /* NULL until WM_CREATE */
    int x, y, w, h; /* content rectangle on screen */
    char title[WM_TITLE_MAX];
};

static struct hy_fb_info fb;
static struct gfx_surface back, wall;
static struct window wins[MAX_WIN];
static int order[MAX_WIN], norder; /* bottom to top */
static int listener;
static int mx, my;
static int drag = -1, drag_dx, drag_dy;
static int pressed = -1; /* window that got the button down */
static struct gfx_rect damage; /* what must be redrawn; empty when w == 0 */
static int quit;
static int cascade;

/* ---- Colors --------------------------------------------------------- */

#define C_BAR       0xE0101820u /* premultiplied: dark, 88% opaque */
#define C_ACCENT    GFX_RGB(0x2E, 0xA8, 0xE0)
#define C_TITLE_ON  GFX_RGB(0x20, 0x7A, 0xB0)
#define C_TITLE_OFF GFX_RGB(0x4A, 0x52, 0x5E)
#define C_TEXT      GFX_RGB(0xF2, 0xF5, 0xF8)
#define C_CLOSE     GFX_RGB(0xE0, 0x4F, 0x4F)

/* ---- Small helpers -------------------------------------------------- */

static void copy_str(char *dst, const char *src, int max)
{
    int i = 0;
    for (; i < max - 1 && src[i] != '\0'; i++) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

static void *alloc_pixels(int w, int h)
{
    long pages = ((long)w * h * 4 + 4095) / 4096;
    long fd = hy_shm_create((size_t)pages);
    if (fd < 0) {
        return NULL;
    }
    void *p = hy_shm_map((int)fd);
    hy_close((int)fd);
    return p;
}

static int top_window(void)
{
    return norder > 0 ? order[norder - 1] : -1;
}

static void raise(int w)
{
    int j = 0;
    for (int i = 0; i < norder; i++) {
        if (order[i] != w) {
            order[j++] = order[i];
        }
    }
    order[j] = w;
    norder = j + 1;
}

static void unlist(int w)
{
    int j = 0;
    for (int i = 0; i < norder; i++) {
        if (order[i] != w) {
            order[j++] = order[i];
        }
    }
    norder = j;
}

static void damage_add(int x, int y, int w, int h)
{
    damage = gfx_union(damage, (struct gfx_rect){ x, y, w, h });
}

/* Window frame with title bar, border and shadow. */
static void damage_window(int w)
{
    if (wins[w].px != NULL) {
        damage_add(wins[w].x - 1, wins[w].y - TITLE_H, wins[w].w + 8, wins[w].h + TITLE_H + 8);
    }
}

#define CURSOR_W 12
#define CURSOR_H 18

static void damage_cursor(void)
{
    damage_add(mx, my, CURSOR_W, CURSOR_H);
}

static void damage_bar(void)
{
    damage_add(0, back.h - BAR_H, back.w, BAR_H);
}

static void send(int w, const void *msg, uint32_t len)
{
    /* Never block on a slow client: drop the event if its queue is full. */
    hy_chan_send(wins[w].chan, msg, len, -1, HY_NONBLOCK);
}

static void drop_window(int w)
{
    hy_close(wins[w].chan);
    damage_window(w);
    unlist(w);
    wins[w].used = 0;
    if (wins[w].px != NULL) {
        hy_shm_unmap(wins[w].px); /* frees the surface once the client unmaps too */
    }
    wins[w].px = NULL;
    if (drag == w) {
        drag = -1;
    }
    if (pressed == w) {
        pressed = -1;
    }
}

/* ---- Desktop -------------------------------------------------------- */

static void draw_wallpaper(void)
{
    gfx_gradient(&wall, 0, 0, wall.w, wall.h, GFX_RGB(0x0B, 0x1D, 0x3A), GFX_RGB(0x12, 0x5E, 0x78));
    /* A hydrogen atom: nucleus and two translucent orbits. */
    int cx = wall.w * 3 / 4, cy = wall.h / 3;
    gfx_circle(&wall, cx, cy, 200, 0x10081018u); /* soft glow */
    gfx_ring(&wall, cx, cy, 170, 2, 0x50507090u);
    gfx_ring(&wall, cx, cy, 110, 2, 0x70608CB0u);
    gfx_circle(&wall, cx, cy, 26, 0xC02AA0D8u);
    gfx_circle(&wall, cx, cy, 14, GFX_RGB(0xE8, 0xF6, 0xFF));
    gfx_circle(&wall, cx + 110, cy, 9, GFX_RGB(0xF7, 0xC9, 0x48));
    int tx = 48, ty = wall.h - BAR_H - 110;
    gfx_text(&wall, tx + 3, ty + 3, "HYDROGEN", 0x60000000u, 6);
    gfx_text(&wall, tx, ty, "HYDROGEN", GFX_RGB(0xE8, 0xF6, 0xFF), 6);
    gfx_text(&wall, tx + 4, ty + 58, "systeme d'exploitation independant", 0xB0B0C0D0u, 2);
}

static const char *const bar_buttons[] = { "Terminal", "Horloge", "Dessin", "Images", "Editeur", "DOOM", "Quitter" };
static const char *const bar_programs[] = { "/bin/term", "/bin/clock", "/bin/paint", "/bin/viewer", "/bin/edit", "/bin/doom", NULL };
#define NBUTTONS 7

static int button_x(int i)
{
    int x = 190;
    for (int k = 0; k < i; k++) {
        x += gfx_text_width(bar_buttons[k], 2) + 32;
    }
    return x;
}

static int button_at(int x, int y)
{
    if (y < back.h - BAR_H) {
        return -1;
    }
    for (int i = 0; i < NBUTTONS; i++) {
        int bx = button_x(i), bw = gfx_text_width(bar_buttons[i], 2) + 20;
        if (x >= bx && x < bx + bw) {
            return i;
        }
    }
    return -1;
}

static void fmt2(char *p, unsigned v)
{
    p[0] = (char)('0' + v / 10 % 10);
    p[1] = (char)('0' + v % 10);
}

static void draw_bar(void)
{
    int y = back.h - BAR_H;
    gfx_fill_blend(&back, 0, y, back.w, BAR_H, C_BAR);
    gfx_fill(&back, 0, y, back.w, 1, C_ACCENT);
    gfx_circle(&back, 24, y + BAR_H / 2, 9, C_ACCENT);
    gfx_text(&back, 42, y + 12, "Hydrogen", C_TEXT, 2);
    for (int i = 0; i < NBUTTONS; i++) {
        int bx = button_x(i), bw = gfx_text_width(bar_buttons[i], 2) + 20;
        int hover = button_at(mx, my) == i;
        gfx_round_rect(&back, bx, y + 6, bw, BAR_H - 12, 6,
                       hover ? GFX_RGB(0x2E, 0x6E, 0x98) : GFX_RGB(0x26, 0x30, 0x3C));
        gfx_text(&back, bx + 10, y + 12, bar_buttons[i], C_TEXT, 2);
    }
    uint64_t s = hy_uptime_ms() / 1000;
    char clock[9] = "00:00:00";
    fmt2(clock, (unsigned)(s / 3600));
    fmt2(clock + 3, (unsigned)(s / 60 % 60));
    fmt2(clock + 6, (unsigned)(s % 60));
    gfx_text(&back, back.w - gfx_text_width(clock, 2) - 16, y + 12, clock, C_TEXT, 2);
}

static void draw_window(int w)
{
    struct window *win = &wins[w];
    if (win->px == NULL) {
        return;
    }
    int focused = w == top_window();
    int fx = win->x - 1, fy = win->y - TITLE_H, fw = win->w + 2;
    gfx_fill_blend(&back, fx + 6, fy + 6, fw, win->h + TITLE_H + 1, 0x50000000u); /* shadow */
    gfx_fill(&back, fx, fy, fw, TITLE_H, focused ? C_TITLE_ON : C_TITLE_OFF);
    gfx_text(&back, win->x + 8, fy + 5, win->title, C_TEXT, 2);
    gfx_round_rect(&back, win->x + win->w - CLOSE_SZ - 4, fy + 4, CLOSE_SZ, CLOSE_SZ, 4, C_CLOSE);
    gfx_text(&back, win->x + win->w - CLOSE_SZ + 1, fy + 9, "x", C_TEXT, 1);
    struct gfx_surface content = { .px = win->px, .w = win->w, .h = win->h, .stride = win->w };
    gfx_blit(&back, win->x, win->y, &content, 0);
    gfx_rect_outline(&back, fx, fy, fw, win->h + TITLE_H + 1, focused ? C_ACCENT : C_TITLE_OFF);
}

/* Arrow cursor: 1 = black outline, 2 = white fill. */
static const char *const cursor_shape[] = {
    "1", "11", "121", "1221", "12221", "122221", "1222221", "12222221", "122222221",
    "1222222221", "12222211111", "1221221", "121 1221", "11  1221", "1    1221", "     1221",
    "      11",
};

static void draw_cursor(void)
{
    for (int j = 0; j < (int)(sizeof cursor_shape / sizeof cursor_shape[0]); j++) {
        for (int i = 0; cursor_shape[j][i] != '\0'; i++) {
            char c = cursor_shape[j][i];
            if (c != ' ') {
                gfx_fill(&back, mx + i, my + j, 1, 1, c == '1' ? GFX_RGB(0, 0, 0) : GFX_RGB(255, 255, 255));
            }
        }
    }
}

static void present(void)
{
    uint8_t *base = (uint8_t *)(uintptr_t)fb.addr;
    int native = fb.red_shift == 16 && fb.green_shift == 8 && fb.blue_shift == 0;
    struct gfx_rect r = back.has_clip ? back.clip : (struct gfx_rect){ 0, 0, back.w, back.h };
    for (int y = r.y; y < r.y + r.h; y++) {
        uint32_t *out = (uint32_t *)(void *)(base + (uint64_t)y * fb.pitch);
        const uint32_t *in = back.px + (uint64_t)y * (uint32_t)back.stride;
        for (int x = r.x; x < r.x + r.w; x++) {
            uint32_t p = in[x];
            if (!native) {
                p = ((p >> 16 & 0xFF) << fb.red_shift) | ((p >> 8 & 0xFF) << fb.green_shift) |
                    ((p & 0xFF) << fb.blue_shift);
            }
            out[x] = p;
        }
    }
}

/* Redraw and copy to the screen only the damaged rectangle. */
static void compose(void)
{
    struct gfx_rect r = damage;
    damage = (struct gfx_rect){ 0, 0, 0, 0 };
    back.has_clip = 0;
    if (!gfx_clip(&back, &r)) {
        return;
    }
    back.clip = r;
    back.has_clip = 1;
    gfx_blit(&back, 0, 0, &wall, 0);
    for (int i = 0; i < norder; i++) {
        draw_window(order[i]);
    }
    draw_bar();
    draw_cursor();
    present();
    back.has_clip = 0;
}

/* Startup animation: an electron circles the nucleus while the name
 * appears (procedural, no image file). */
static void splash(void)
{
    static const int dx[16] = { 100, 92, 71, 38, 0, -38, -71, -92, -100, -92, -71, -38, 0, 38, 71, 92 };
    static const int dy[16] = { 0, 38, 71, 92, 100, 92, 71, 38, 0, -38, -71, -92, -100, -92, -71, -38 };
    int cx = back.w / 2, cy = back.h / 2 - 60;
    for (int f = 0; f < 32; f++) {
        gfx_fill(&back, 0, 0, back.w, back.h, GFX_RGB(0x08, 0x10, 0x1C));
        gfx_circle(&back, cx, cy, 102, GFX_RGB(0x1A, 0x3A, 0x5A));
        gfx_circle(&back, cx, cy, 98, GFX_RGB(0x08, 0x10, 0x1C));
        gfx_circle(&back, cx, cy, 22, C_ACCENT);
        gfx_circle(&back, cx + dx[f % 16], cy + dy[f % 16], 9, GFX_RGB(0xF7, 0xC9, 0x48));
        const char *name = "HYDROGEN";
        int shown = f / 3 < 8 ? f / 3 + 1 : 8;
        char part[9];
        for (int i = 0; i < 8; i++) {
            part[i] = i < shown ? name[i] : ' ';
        }
        part[8] = '\0';
        gfx_text(&back, cx - gfx_text_width(name, 5) / 2, cy + 140, part, C_TEXT, 5);
        present();
        hy_sleep_ms(30);
    }
}

/* ---- Clients -------------------------------------------------------- */

static void launch(const char *path)
{
    const char *argv[] = { path, NULL };
    long pid = hy_spawn(path, argv);
    if (pid < 0) {
        hy_printf("[gui] cannot start %s (error %ld)\n", path, -pid);
    }
}

static void accept_client(void)
{
    struct hy_msg m;
    char buf[16];
    m.data = buf;
    m.len = sizeof buf;
    if (hy_chan_recv(listener, &m, HY_NONBLOCK) <= 0 || m.fd < 0) {
        return;
    }
    for (int w = 0; w < MAX_WIN; w++) {
        if (!wins[w].used) {
            wins[w] = (struct window){ .used = 1, .chan = m.fd };
            return;
        }
    }
    hy_close(m.fd); /* full: the client sees end of file */
}

static void client_message(int w)
{
    union {
        uint32_t type;
        struct wm_create create;
        uint8_t raw[HY_CHAN_MSG_MAX];
    } u;
    struct hy_msg m = { .data = &u, .len = sizeof u, .fd = -1 };
    long n = hy_chan_recv(wins[w].chan, &m, HY_NONBLOCK);
    if (n == -HY_EAGAIN) {
        return;
    }
    if (m.fd >= 0) {
        hy_close(m.fd);
    }
    if (n <= 0) {
        drop_window(w); /* end of file: the client is gone */
        return;
    }
    struct window *win = &wins[w];
    if (u.type == WM_CREATE && win->px == NULL && n >= (long)sizeof u.create) {
        int cw = (int)u.create.width, ch = (int)u.create.height;
        if (cw < 32 || ch < 16 || cw > WM_MAX_W || ch > WM_MAX_H) {
            drop_window(w);
            return;
        }
        long pages = ((long)cw * ch * 4 + 4095) / 4096;
        long fd = hy_shm_create((size_t)pages);
        void *px = fd >= 0 ? hy_shm_map((int)fd) : NULL;
        if (px == NULL) {
            if (fd >= 0) {
                hy_close((int)fd);
            }
            drop_window(w);
            return;
        }
        win->px = px;
        win->w = cw;
        win->h = ch;
        win->x = 60 + cascade * 36;
        win->y = 50 + TITLE_H + cascade * 30;
        cascade = (cascade + 1) % 8;
        copy_str(win->title, u.create.title, WM_TITLE_MAX);
        struct wm_created c = { WM_CREATED, (uint32_t)cw, (uint32_t)ch, (uint32_t)cw };
        hy_chan_send(win->chan, &c, sizeof c, (int)fd, 0);
        hy_close((int)fd);
        if (top_window() >= 0) {
            damage_window(top_window()); /* loses the focus color */
        }
        raise(w);
        damage_window(w);
    } else if (u.type == WM_DAMAGE) {
        damage_add(win->x, win->y, win->w, win->h);
    }
}

/* ---- Input ---------------------------------------------------------- */

static int window_at(int x, int y, int *in_title)
{
    for (int i = norder - 1; i >= 0; i--) {
        struct window *win = &wins[order[i]];
        if (win->px == NULL) {
            continue;
        }
        if (x >= win->x - 1 && x <= win->x + win->w && y >= win->y - TITLE_H && y < win->y + win->h) {
            *in_title = y < win->y;
            return order[i];
        }
    }
    return -1;
}

static void mouse_to(int w, uint32_t event, uint32_t button)
{
    struct wm_mouse m = { WM_MOUSE, event, mx - wins[w].x, my - wins[w].y, button };
    send(w, &m, sizeof m);
}

static void on_button(uint32_t button, int down)
{
    if (!down) {
        if (pressed >= 0) {
            mouse_to(pressed, HY_EV_BUTTON_UP, button);
        }
        drag = -1;
        pressed = -1;
        return;
    }
    if (button != HY_BUTTON_LEFT) {
        return;
    }
    int b = button_at(mx, my);
    if (b >= 0) {
        if (bar_programs[b] != NULL) {
            launch(bar_programs[b]);
        } else {
            quit = 1;
        }
        return;
    }
    int in_title = 0;
    int w = window_at(mx, my, &in_title);
    if (w < 0) {
        return;
    }
    if (w != top_window()) {
        damage_window(top_window()); /* loses the focus color */
        raise(w);
        damage_window(w);
    }
    struct window *win = &wins[w];
    if (in_title) {
        if (mx >= win->x + win->w - CLOSE_SZ - 4) {
            uint32_t type = WM_CLOSE;
            send(w, &type, sizeof type);
            return;
        }
        drag = w;
        drag_dx = mx - win->x;
        drag_dy = my - win->y;
        return;
    }
    pressed = w;
    mouse_to(w, HY_EV_BUTTON_DOWN, button);
}

static void handle_input(void)
{
    struct hy_input_event ev[32];
    long n;
    while ((n = hy_input_read(ev, 32)) > 0) {
        for (long i = 0; i < n; i++) {
            switch (ev[i].type) {
            case HY_EV_MOUSE_MOVE:
                damage_cursor();
                if (my >= back.h - BAR_H - CURSOR_H) {
                    damage_bar(); /* button hover */
                }
                if (drag >= 0) {
                    damage_window(drag);
                }
                mx += ev[i].dx;
                my += ev[i].dy;
                mx = mx < 0 ? 0 : (mx >= back.w ? back.w - 1 : mx);
                my = my < 0 ? 0 : (my >= back.h ? back.h - 1 : my);
                if (drag >= 0) {
                    wins[drag].x = mx - drag_dx;
                    wins[drag].y = my - drag_dy;
                    if (wins[drag].y < TITLE_H) {
                        wins[drag].y = TITLE_H;
                    }
                    damage_window(drag);
                } else if (pressed >= 0) {
                    mouse_to(pressed, HY_EV_MOUSE_MOVE, 0);
                }
                damage_cursor();
                if (my >= back.h - BAR_H - CURSOR_H) {
                    damage_bar();
                }
                break;
            case HY_EV_BUTTON_DOWN:
                on_button(ev[i].code, 1);
                break;
            case HY_EV_BUTTON_UP:
                on_button(ev[i].code, 0);
                break;
            case HY_EV_KEY_DOWN:
                if (ev[i].code == 0x0E && (ev[i].mods & HY_MOD_CTRL) && (ev[i].mods & HY_MOD_ALT)) {
                    quit = 1;
                    break;
                }
                /* fall through */
            case HY_EV_KEY_UP: {
                int w = top_window();
                if (w >= 0 && wins[w].px != NULL) {
                    struct wm_key k = { WM_KEY, ev[i].type == HY_EV_KEY_DOWN, ev[i].code, ev[i].ch, ev[i].mods };
                    send(w, &k, sizeof k);
                }
                break;
            }
            default:
                break;
            }
        }
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    long r = hy_fb_acquire(&fb);
    if (r < 0) {
        hy_printf("gui: cannot take the screen (error %ld)\n", -r);
        return 1;
    }
    back = (struct gfx_surface){ .px = alloc_pixels((int)fb.width, (int)fb.height), .w = (int)fb.width,
                                 .h = (int)fb.height, .stride = (int)fb.width };
    wall = (struct gfx_surface){ .px = alloc_pixels((int)fb.width, (int)fb.height), .w = (int)fb.width,
                                 .h = (int)fb.height, .stride = (int)fb.width };
    if (back.px == NULL || wall.px == NULL) {
        hy_printf("gui: out of memory\n");
        return 1;
    }
    int32_t ends[2];
    if (hy_chan_create(ends) < 0 || hy_service_register(WM_SERVICE, ends[0]) < 0) {
        hy_printf("gui: cannot register the compositor service\n");
        return 1;
    }
    listener = ends[0];
    hy_close(ends[1]);
    mx = back.w / 2;
    my = back.h / 2;

    splash();
    draw_wallpaper();
    damage_add(0, 0, back.w, back.h);
    hy_printf("[gui] desktop ready (%ux%u)\n", fb.width, fb.height);
    launch("/bin/clock");

    uint64_t last_second = hy_uptime_ms() / 1000;
    while (!quit) {
        struct hy_pollfd pf[2 + MAX_WIN];
        int map[2 + MAX_WIN];
        int n = 0;
        pf[n++] = (struct hy_pollfd){ listener, 0, 0 };
        pf[n++] = (struct hy_pollfd){ HY_POLL_INPUT, 0, 0 };
        for (int w = 0; w < MAX_WIN; w++) {
            if (wins[w].used) {
                map[n] = w;
                pf[n++] = (struct hy_pollfd){ wins[w].chan, 0, 0 };
            }
        }
        hy_poll(pf, (size_t)n, 250);
        if (pf[0].revents) {
            accept_client();
        }
        if (pf[1].revents) {
            handle_input();
        }
        for (int i = 2; i < n; i++) {
            if (pf[i].revents && wins[map[i]].used) {
                client_message(map[i]);
            }
        }
        uint64_t sec = hy_uptime_ms() / 1000;
        if (sec != last_second) {
            last_second = sec;
            damage_bar(); /* bar clock */
        }
        if (damage.w > 0) {
            compose();
        }
    }
    for (int w = 0; w < MAX_WIN; w++) {
        if (wins[w].used) {
            uint32_t type = WM_CLOSE;
            send(w, &type, sizeof type);
        }
    }
    hy_printf("[gui] leaving the desktop\n");
    return 0;
}
