/* Text editor window for Hydrogen programs (and any text file).
 * Usage: edit [path] (default /data/programme.hy).
 * Keys: arrows, Home, End, Delete, Backspace, Tab; Ctrl+S saves;
 * Ctrl+R saves and runs the file with /bin/hy, its output in the bottom
 * pane; while it runs, typed lines go to the program (for lire()). */

#include "gfx.h"
#include "hy.h"
#include "wmclient.h"

#include <hydrogen/wm.h>

#define W 800
#define H 600
#define BAR 22
#define OUT_H 170
#define TEXT_Y (BAR + 4)
#define TEXT_H (H - BAR - OUT_H - 8)
#define GUTTER 40
#define CW 8
#define LH 12
#define COLS ((W - GUTTER - 8) / CW)
#define ROWS (TEXT_H / LH)
#define OUT_ROWS ((OUT_H - 22) / LH)
#define MAXTEXT 65536
#define DEFAULT_PATH "/data/programme.hy"

#define C_BG      GFX_RGB(0x12, 0x17, 0x1F)
#define C_GUTTER  GFX_RGB(0x0C, 0x10, 0x16)
#define C_LINENO  GFX_RGB(0x4A, 0x55, 0x66)
#define C_TEXT    GFX_RGB(0xD8, 0xE2, 0xEC)
#define C_KEYWORD GFX_RGB(0x4F, 0xB6, 0xF0)
#define C_STRING  GFX_RGB(0xF7, 0xC9, 0x48)
#define C_NUMBER  GFX_RGB(0xE8, 0x8C, 0x5A)
#define C_COMMENT GFX_RGB(0x6A, 0x78, 0x88)
#define C_BAR     GFX_RGB(0x26, 0x30, 0x3C)
#define C_CURSOR  GFX_RGB(0x2E, 0xA8, 0xE0)
#define C_OUT_BG  GFX_RGB(0x08, 0x0B, 0x10)

static char text[MAXTEXT];
static int len, cur, top;
static char path[256];
static int modified;
static const char *status = "";
static char out[4096];
static int outlen;
static char input[128];
static int inlen;
static int running, prog = -1;
static long prog_pid;
static struct gfx_surface s;

static const char *const template_text =
    "algorithme MonProgramme\n"
    "\n"
    "variables\n"
    "    i : entier\n"
    "debut\n"
    "    pour i de 1 a 3 faire\n"
    "        ecrire(\"Bonjour \", i)\n"
    "    fin pour\n"
    "fin\n";

static const char *const keywords[] = {
    "algorithme", "variables", "debut", "fin", "si", "alors", "sinon", "tant", "que", "faire", "pour",
    "de", "a", "pas", "repeter", "jusqu", "fonction", "procedure", "retourner", "et", "ou", "non",
    "mod", "vrai", "faux", "entier", "booleen", "chaine", "tableau", "ecrire", "lire", "longueur", NULL,
};

/* ---- Text buffer ---------------------------------------------------- */

static int line_start(int pos)
{
    while (pos > 0 && text[pos - 1] != '\n') {
        pos--;
    }
    return pos;
}

static int line_end(int pos)
{
    while (pos < len && text[pos] != '\n') {
        pos++;
    }
    return pos;
}

static int line_of(int pos)
{
    int n = 0;
    for (int i = 0; i < pos; i++) {
        n += text[i] == '\n';
    }
    return n;
}

static void insert(char c)
{
    if (len >= MAXTEXT - 1) {
        status = "fichier trop grand";
        return;
    }
    for (int i = len; i > cur; i--) {
        text[i] = text[i - 1];
    }
    text[cur++] = c;
    len++;
    modified = 1;
}

static void erase(int pos)
{
    if (pos < 0 || pos >= len) {
        return;
    }
    for (int i = pos; i < len - 1; i++) {
        text[i] = text[i + 1];
    }
    len--;
    modified = 1;
}

static void move_vertical(int dir)
{
    int start = line_start(cur), col = cur - start;
    int target;
    if (dir < 0) {
        if (start == 0) {
            return;
        }
        target = line_start(start - 1);
    } else {
        int end = line_end(cur);
        if (end == len) {
            return;
        }
        target = end + 1;
    }
    int tend = line_end(target);
    cur = target + col < tend ? target + col : tend;
}

/* ---- Files ---------------------------------------------------------- */

static void load(void)
{
    struct hy_stat st;
    long fd = hy_stat(path, &st) == 0 && st.size < MAXTEXT ? hy_open(path, HY_O_RDONLY) : -1;
    if (fd < 0) {
        for (len = 0; template_text[len] != '\0'; len++) {
            text[len] = template_text[len];
        }
        status = "nouveau fichier";
        return;
    }
    len = 0;
    long n;
    while (len < MAXTEXT - 1 && (n = hy_read((int)fd, text + len, (size_t)(MAXTEXT - 1 - len))) > 0) {
        len += (int)n;
    }
    hy_close((int)fd);
    status = "fichier ouvert";
}

static int save(void)
{
    long fd = hy_open(path, HY_O_WRONLY | HY_O_CREAT | HY_O_TRUNC);
    long r = fd;
    if (fd >= 0) {
        int done = 0;
        while (done < len && r >= 0) {
            r = hy_write((int)fd, text + done, (size_t)(len - done));
            done += r > 0 ? (int)r : 0;
            if (r == 0) {
                r = -HY_EIO;
            }
        }
        hy_close((int)fd);
    }
    if (r < 0) {
        status = "echec de l'enregistrement";
        hy_printf("[edit] save %s failed: %ld\n", path, r);
        return -1;
    }
    modified = 0;
    status = "enregistre";
    hy_printf("[edit] saved %s (%d bytes)\n", path, len);
    return 0;
}

/* ---- Program output ------------------------------------------------- */

static void out_add(const char *p, int n)
{
    for (int i = 0; i < n; i++) {
        if (outlen == (int)sizeof out) {
            /* keep the newest half */
            int half = outlen / 2;
            for (int k = 0; k < outlen - half; k++) {
                out[k] = out[k + half];
            }
            outlen -= half;
        }
        out[outlen++] = p[i];
    }
}

static void out_str(const char *p)
{
    int n = 0;
    while (p[n] != '\0') {
        n++;
    }
    out_add(p, n);
}

static void run(void)
{
    if (running) {
        status = "un programme tourne deja";
        return;
    }
    if (save() != 0) {
        return;
    }
    outlen = 0;
    out_str("$ hy ");
    out_str(path);
    out_str("\n");
    int32_t ends[2];
    if (hy_chan_create(ends) < 0) {
        status = "impossible de lancer hy";
        return;
    }
    const char *argv[] = { "/bin/hy", path, NULL };
    int32_t fds[3] = { ends[1], ends[1], ends[1] };
    prog_pid = hy_spawn_fds("/bin/hy", argv, fds);
    hy_close(ends[1]);
    if (prog_pid < 0) {
        hy_close(ends[0]);
        status = "impossible de lancer hy";
        return;
    }
    prog = ends[0];
    running = 1;
    inlen = 0;
    status = "execution...";
}

static void program_output(void)
{
    char buf[HY_CHAN_MSG_MAX];
    long n = hy_read(prog, buf, sizeof buf);
    if (n > 0) {
        out_add(buf, (int)n);
        return;
    }
    hy_close(prog);
    prog = -1;
    running = 0;
    int code = 0;
    hy_wait(prog_pid, &code);
    char line[48] = "[termine, code ";
    int k = 15;
    if (code < 0) {
        line[k++] = '-';
        code = -code;
    }
    if (code >= 100) {
        line[k++] = (char)('0' + code / 100 % 10);
    }
    if (code >= 10) {
        line[k++] = (char)('0' + code / 10 % 10);
    }
    line[k++] = (char)('0' + code % 10);
    line[k++] = ']';
    line[k++] = '\n';
    line[k] = '\0';
    out_str(line);
    status = code == 0 ? "programme termine" : "programme termine avec une erreur";
    hy_printf("[edit] run finished, status %d\n", code);
}

/* ---- Drawing -------------------------------------------------------- */

static int is_word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static int is_keyword(const char *w, int n)
{
    for (int k = 0; keywords[k] != NULL; k++) {
        int i = 0;
        while (i < n && keywords[k][i] != '\0' && (w[i] | 0x20) == keywords[k][i]) {
            i++;
        }
        if (i == n && keywords[k][i] == '\0') {
            return 1;
        }
    }
    return 0;
}

static void draw_char(int x, int y, char c, uint32_t color)
{
    char t[2] = { (unsigned char)c < 0x20 ? ' ' : c, '\0' };
    gfx_text(&s, x, y, t, color, 1);
}

/* One line with simple syntax colors. */
static void draw_line(int y, int from, int to)
{
    int x = GUTTER + 4, col = 0;
    int in_string = 0;
    for (int i = from; i < to && col < COLS; i++, col++) {
        char c = text[i];
        if (!in_string && c == '/' && i + 1 < to && text[i + 1] == '/') {
            for (; i < to && col < COLS; i++, col++) {
                draw_char(x + col * CW, y, text[i], C_COMMENT);
            }
            return;
        }
        if (c == '"') {
            draw_char(x + col * CW, y, c, C_STRING);
            in_string = !in_string;
            continue;
        }
        if (in_string) {
            draw_char(x + col * CW, y, c, C_STRING);
            continue;
        }
        if (is_word_char(c) && (i == from || !is_word_char(text[i - 1]))) {
            int n = 0;
            while (i + n < to && is_word_char(text[i + n])) {
                n++;
            }
            uint32_t color = (c >= '0' && c <= '9') ? C_NUMBER : is_keyword(text + i, n) ? C_KEYWORD : C_TEXT;
            for (int k = 0; k < n && col < COLS; k++, col++) {
                draw_char(x + col * CW, y, text[i + k], color);
            }
            i += n - 1;
            col--;
            continue;
        }
        draw_char(x + col * CW, y, c, C_TEXT);
    }
}

static void number(char *buf, int v)
{
    char t[12];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v > 0);
    int k = 0;
    while (n > 0) {
        buf[k++] = t[--n];
    }
    buf[k] = '\0';
}

static void draw(void)
{
    int cline = line_of(cur);
    if (cline < top) {
        top = cline;
    }
    if (cline >= top + ROWS) {
        top = cline - ROWS + 1;
    }

    gfx_fill(&s, 0, 0, W, H, C_BG);
    gfx_fill(&s, 0, 0, W, BAR, C_BAR);
    int x = gfx_text(&s, 8, 7, path, C_TEXT, 1);
    if (modified) {
        x = gfx_text(&s, x, 7, " *", C_STRING, 1);
    }
    gfx_text(&s, x + 16, 7, status, C_LINENO, 1);
    const char *help = "Ctrl+S enregistrer  Ctrl+R executer";
    gfx_text(&s, W - gfx_text_width(help, 1) - 8, 7, help, C_TEXT, 1);

    gfx_fill(&s, 0, BAR, GUTTER, TEXT_H + 8, C_GUTTER);
    int pos = 0;
    for (int l = 0; l < top && pos < len; l++) {
        pos = line_end(pos) + 1;
    }
    for (int r = 0; r < ROWS; r++) {
        int line = top + r;
        if (pos > len) {
            break;
        }
        int y = TEXT_Y + r * LH;
        char num[12];
        number(num, line + 1);
        gfx_text(&s, GUTTER - 6 - gfx_text_width(num, 1), y, num, line == cline ? C_TEXT : C_LINENO, 1);
        int end = line_end(pos);
        draw_line(y, pos, end);
        if (line == cline) {
            int col = cur - pos;
            if (col < COLS) {
                gfx_fill(&s, GUTTER + 4 + col * CW, y - 1, 2, 10, C_CURSOR);
            }
        }
        if (end >= len) {
            break;
        }
        pos = end + 1;
    }

    int oy = H - OUT_H;
    gfx_fill(&s, 0, oy, W, OUT_H, C_OUT_BG);
    gfx_fill(&s, 0, oy, W, 1, C_CURSOR);
    gfx_text(&s, 8, oy + 6, running ? "Sortie (le programme tourne, Entree envoie une ligne)" : "Sortie", C_LINENO, 1);
    /* Last OUT_ROWS lines of the output, plus the input being typed. */
    int rows_needed = running ? OUT_ROWS - 1 : OUT_ROWS;
    int start = outlen, count = 0;
    while (start > 0 && count < rows_needed) {
        start--;
        if (start > 0 && out[start - 1] == '\n') {
            count++;
        }
    }
    int y = oy + 20, col = 0;
    for (int i = start; i < outlen; i++) {
        if (out[i] == '\n') {
            y += LH;
            col = 0;
            continue;
        }
        if (col < COLS + 4) {
            draw_char(8 + col * CW, y, out[i], C_TEXT);
        }
        col++;
    }
    if (running) {
        for (int i = 0; i < inlen; i++) {
            draw_char(8 + (col + i) * CW, y, input[i], C_STRING);
        }
        gfx_fill(&s, 8 + (col + inlen) * CW, y + 8, CW, 2, C_CURSOR);
    }
}

/* ---- Keys ----------------------------------------------------------- */

#define KEY_S 0x1F
#define KEY_R 0x13
#define KEY_UP 0xC8
#define KEY_DOWN 0xD0
#define KEY_LEFT 0xCB
#define KEY_RIGHT 0xCD
#define KEY_HOME 0xC7
#define KEY_END 0xCF
#define KEY_DELETE 0xD3
#define KEY_PGUP 0xC9
#define KEY_PGDN 0xD1

static void key(const struct wm_key *k)
{
    if (!k->down) {
        return;
    }
    if (k->mods & HY_MOD_CTRL) {
        if (k->code == KEY_S) {
            save();
        } else if (k->code == KEY_R) {
            run();
        }
        return;
    }
    char c = (char)k->ch;
    if (running) {
        /* Typing goes to the running program, one line at a time. */
        if (c == '\n') {
            input[inlen++] = '\n';
            out_add(input, inlen);
            hy_write(prog, input, (size_t)inlen);
            inlen = 0;
        } else if (c == '\b') {
            inlen -= inlen > 0;
        } else if ((unsigned char)c >= 0x20 && inlen < (int)sizeof input - 2) {
            input[inlen++] = c;
        }
        return;
    }
    switch (k->code) {
    case KEY_LEFT: cur -= cur > 0; return;
    case KEY_RIGHT: cur += cur < len; return;
    case KEY_UP: move_vertical(-1); return;
    case KEY_DOWN: move_vertical(1); return;
    case KEY_HOME: cur = line_start(cur); return;
    case KEY_END: cur = line_end(cur); return;
    case KEY_PGUP: for (int i = 0; i < ROWS; i++) move_vertical(-1); return;
    case KEY_PGDN: for (int i = 0; i < ROWS; i++) move_vertical(1); return;
    case KEY_DELETE: erase(cur); return;
    default: break;
    }
    if (c == '\b') {
        if (cur > 0) {
            erase(--cur);
        }
    } else if (c == '\t') {
        for (int i = 0; i < 4; i++) {
            insert(' ');
        }
    } else if (c == '\n') {
        /* keep the indentation of the current line */
        int start = line_start(cur), indent = 0;
        while (start + indent < cur && text[start + indent] == ' ') {
            indent++;
        }
        insert('\n');
        for (int i = 0; i < indent; i++) {
            insert(' ');
        }
    } else if ((unsigned char)c >= 0x20) {
        insert(c);
    }
}

int main(int argc, char **argv)
{
    const char *p = argc > 1 ? argv[1] : DEFAULT_PATH;
    int n = 0;
    for (; p[n] != '\0' && n < (int)sizeof path - 1; n++) {
        path[n] = p[n];
    }
    path[n] = '\0';
    int win = wm_open(W, H, "Editeur", &s);
    if (win < 0) {
        hy_printf("edit: no compositor (error %d)\n", -win);
        return 1;
    }
    load();
    hy_printf("[edit] editing %s\n", path);
    for (;;) {
        draw();
        wm_damage(win);
        struct hy_pollfd pf[2] = { { win, 0, 0 }, { prog, 0, 0 } };
        hy_poll(pf, running ? 2 : 1, -1);
        if (running && pf[1].revents) {
            program_output();
        }
        if (pf[0].revents) {
            uint8_t buf[HY_CHAN_MSG_MAX];
            struct hy_msg m = { .data = buf, .len = sizeof buf, .fd = -1 };
            long r = hy_chan_recv(win, &m, HY_NONBLOCK);
            if (r == 0) {
                break;
            }
            uint32_t type = r >= 4 ? *(uint32_t *)(void *)buf : 0;
            if (type == WM_CLOSE) {
                break;
            }
            if (type == WM_KEY && r >= (long)sizeof(struct wm_key)) {
                key((const struct wm_key *)(const void *)buf);
            }
        }
    }
    if (running) {
        hy_close(prog); /* the program sees the end of its input */
    }
    return 0;
}
