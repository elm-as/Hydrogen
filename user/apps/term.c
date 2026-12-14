/* Terminal window: runs /bin/sh with its input and output on a channel.
 * Echo and line editing happen here; the shell gets whole lines. */

#include "gfx.h"
#include "hy.h"
#include "wmclient.h"

#include <hydrogen/wm.h>

#define COLS 80
#define ROWS 30
#define CW 8
#define CH 12
#define PAD 6

static char grid[ROWS][COLS];
static int row, col;
static char line[200];
static int len;
static struct gfx_surface s;

#define FG GFX_RGB(0xD8, 0xE2, 0xEC)
#define BG GFX_RGB(0x0E, 0x14, 0x1C)

static void scroll(void)
{
    for (int r = 1; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            grid[r - 1][c] = grid[r][c];
        }
    }
    for (int c = 0; c < COLS; c++) {
        grid[ROWS - 1][c] = ' ';
    }
}

static void put(char c)
{
    if (c == '\n') {
        col = 0;
        if (++row == ROWS) {
            scroll();
            row = ROWS - 1;
        }
        return;
    }
    if (c == '\b') {
        if (col > 0) {
            grid[row][--col] = ' ';
        }
        return;
    }
    if ((unsigned char)c < 0x20) {
        return;
    }
    if (col == COLS) {
        put('\n');
    }
    grid[row][col++] = c;
}

static void draw(void)
{
    gfx_fill(&s, 0, 0, s.w, s.h, BG);
    char text[COLS + 1];
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            text[c] = grid[r][c];
        }
        text[COLS] = '\0';
        gfx_text(&s, PAD, PAD + r * CH, text, FG, 1);
    }
    gfx_fill(&s, PAD + col * CW, PAD + row * CH + 8, CW, 2, GFX_RGB(0x2E, 0xA8, 0xE0)); /* cursor */
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            grid[r][c] = ' ';
        }
    }
    int win = wm_open(COLS * CW + 2 * PAD, ROWS * CH + 2 * PAD, "Terminal", &s);
    if (win < 0) {
        hy_printf("term: no compositor (error %d)\n", -win);
        return 1;
    }
    int32_t ends[2];
    if (hy_chan_create(ends) < 0) {
        return 1;
    }
    const char *sh_argv[] = { "/bin/sh", NULL };
    int32_t fds[3] = { ends[1], ends[1], ends[1] };
    long pid = hy_spawn_fds("/bin/sh", sh_argv, fds);
    hy_close(ends[1]);
    if (pid < 0) {
        return 1;
    }
    int sh = ends[0];
    draw();
    wm_damage(win);
    for (;;) {
        struct hy_pollfd pf[2] = { { win, 0, 0 }, { sh, 0, 0 } };
        hy_poll(pf, 2, -1);
        int changed = 0;
        if (pf[1].revents) {
            char buf[HY_CHAN_MSG_MAX];
            long n = hy_read(sh, buf, sizeof buf);
            if (n <= 0) {
                break; /* the shell exited */
            }
            for (long i = 0; i < n; i++) {
                put(buf[i]);
            }
            changed = 1;
        }
        if (pf[0].revents) {
            uint8_t buf[HY_CHAN_MSG_MAX];
            struct hy_msg m = { .data = buf, .len = sizeof buf, .fd = -1 };
            long n = hy_chan_recv(win, &m, HY_NONBLOCK);
            if (n == 0) {
                break; /* compositor gone */
            }
            uint32_t type = n >= 4 ? *(uint32_t *)(void *)buf : 0;
            if (type == WM_CLOSE) {
                break;
            }
            if (type == WM_KEY && n >= (long)sizeof(struct wm_key)) {
                struct wm_key *k = (struct wm_key *)(void *)buf;
                char c = (char)k->ch;
                if (k->down && c != 0 && !(k->mods & HY_MOD_CTRL)) {
                    if (c == '\n') {
                        put('\n');
                        line[len++] = '\n';
                        hy_write(sh, line, (size_t)len);
                        len = 0;
                    } else if (c == '\b') {
                        if (len > 0) {
                            len--;
                            put('\b');
                        }
                    } else if (len < (int)sizeof line - 2 && (unsigned char)c >= 0x20) {
                        line[len++] = c;
                        put(c);
                    }
                    changed = 1;
                }
            }
        }
        if (changed) {
            draw();
            wm_damage(win);
        }
    }
    hy_close(sh); /* the shell sees end of file and exits */
    int status;
    hy_wait(pid, &status);
    return 0;
}
