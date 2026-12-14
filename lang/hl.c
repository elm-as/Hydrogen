/* Hydrogen language: lexer, single-pass compiler and HVM (ADR 0012).
 *
 * The compiler reads tokens and emits bytecode directly, checking types
 * as it goes; there is no syntax tree. Values on the HVM stack are 64-bit:
 * an integer, a boolean (0 or 1) or a pointer to an immutable string.
 * Types are known at compile time, so values carry no tag.
 *
 * Messages are plain ASCII (no accents) because the Hydrogen console
 * font has no accented letters yet. */

#include "hl.h"

#include <stdint.h>

typedef long long i64;
typedef unsigned long long u64;

#define NAME_LEN    48
#define MAX_VARS    64
#define MAX_FUNCS   64
#define MAX_PARAMS  8
#define MAX_PATCHES 64
#define STR_LIT_MAX 1024
#define STACK_SIZE  8192
#define MAX_DEPTH   512

/* ---- Small helpers (no C library) ---------------------------------- */

static void copy_bytes(void *dst, const void *src, size_t n)
{
    char *d = dst;
    const char *s = src;
    while (n-- > 0) {
        *d++ = *s++;
    }
}

static int same_text(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* Bounded text buffer for messages. */
struct sbuf {
    char *p;
    size_t cap, len;
};

static void sb_put(struct sbuf *b, const char *s)
{
    for (; s != NULL && *s != '\0'; s++) {
        if (b->len + 1 < b->cap) {
            b->p[b->len++] = *s;
        }
    }
    if (b->cap > 0) {
        b->p[b->len] = '\0';
    }
}

/* Decimal text of v; returns its length. buf needs 21 bytes. */
static int int_text(i64 v, char *buf)
{
    char t[21];
    int n = 0;
    u64 u = v < 0 ? (u64)0 - (u64)v : (u64)v;
    do {
        t[n++] = (char)('0' + u % 10);
        u /= 10;
    } while (u != 0);
    int k = 0;
    if (v < 0) {
        buf[k++] = '-';
    }
    while (n > 0) {
        buf[k++] = t[--n];
    }
    buf[k] = '\0';
    return k;
}

static void sb_int(struct sbuf *b, i64 v)
{
    char t[24];
    int_text(v, t);
    sb_put(b, t);
}

/* ---- Strings -------------------------------------------------------- */

struct hl_str {
    i64 len;
    char d[];
};

static struct hl_str *str_new(const char *s, i64 n)
{
    struct hl_str *r = hl_alloc(sizeof *r + (size_t)n + 1);
    if (r != NULL) {
        r->len = n;
        copy_bytes(r->d, s, (size_t)n);
        r->d[n] = '\0';
    }
    return r;
}

/* ---- Program -------------------------------------------------------- */

enum type { TY_NONE, TY_INT, TY_BOOL, TY_STR };

static const char *type_name(int t)
{
    switch (t) {
    case TY_INT: return "entier";
    case TY_BOOL: return "booleen";
    case TY_STR: return "chaine";
    default: return "rien";
    }
}

struct hl_func {
    char name[NAME_LEN];
    int nparams;
    int ptypes[MAX_PARAMS];
    int ret; /* TY_NONE: procedure */
    uint32_t entry;
    int nlocals;
};

struct hl_program {
    uint8_t *code;
    uint32_t *lines;
    uint32_t len, cap;
    struct hl_func funcs[MAX_FUNCS];
    int nfuncs;
    int main_func;
};

enum op {
    OP_HALT, OP_PUSH, OP_LOAD, OP_STORE, OP_ALOAD, OP_ASTORE,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_NEG,
    OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_SEQ, OP_SNE,
    OP_CONCAT, OP_NOT, OP_AND, OP_OR,
    OP_JMP, OP_JZ, OP_CALL, OP_RET, OP_RETV, OP_POP,
    OP_PRINT, OP_PRINTNL, OP_READ, OP_TOINT, OP_TOSTR, OP_LEN, OP_NORET,
};

/* ---- Lexer ---------------------------------------------------------- */

enum tok {
    T_EOF, T_IDENT, T_INT, T_STR, T_ASSIGN, T_LP, T_RP, T_LB, T_RB, T_COMMA, T_COLON,
    T_PLUS, T_MINUS, T_STAR, T_SLASH, T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE,
    K_ALGORITHME, K_VARIABLES, K_DEBUT, K_FIN, K_SI, K_ALORS, K_SINON, K_TANT, K_FAIRE,
    K_POUR, K_REPETER, K_JUSQUA, K_FONCTION, K_PROCEDURE, K_RETOURNER, K_ET, K_OU,
    K_NON, K_MOD, K_VRAI, K_FAUX, K_ENTIER, K_BOOLEEN, K_CHAINE, K_TABLEAU, K_ECRIRE,
    K_LIRE, K_LONGUEUR,
};

static const struct {
    const char *word;
    int kind;
} keywords[] = {
    { "algorithme", K_ALGORITHME }, { "variables", K_VARIABLES }, { "debut", K_DEBUT },
    { "fin", K_FIN }, { "si", K_SI }, { "alors", K_ALORS }, { "sinon", K_SINON },
    { "tant", K_TANT }, { "faire", K_FAIRE }, { "pour", K_POUR }, { "repeter", K_REPETER },
    { "fonction", K_FONCTION }, { "procedure", K_PROCEDURE }, { "retourner", K_RETOURNER },
    { "et", K_ET }, { "ou", K_OU }, { "non", K_NON }, { "mod", K_MOD }, { "vrai", K_VRAI },
    { "faux", K_FAUX }, { "entier", K_ENTIER }, { "booleen", K_BOOLEEN }, { "chaine", K_CHAINE },
    { "tableau", K_TABLEAU }, { "ecrire", K_ECRIRE }, { "lire", K_LIRE },
    { "longueur", K_LONGUEUR },
};

struct token {
    int kind;
    int line, col;
    i64 ival;
    char name[NAME_LEN];  /* identifier, accents removed */
    char lower[NAME_LEN]; /* same, lower case */
    struct hl_str *str;
};

struct var {
    char name[NAME_LEN];
    int type;
    int slot;
    int len; /* array length, 0 for a scalar */
};

struct comp {
    const char *src;
    size_t n, i;
    int line, col;
    struct token tok;
    int prev_line;
    struct hl_program *p;
    struct sbuf err;
    int failed;
    struct var vars[MAX_VARS];
    int nvars;
    int nslots;
    int func; /* index of the function being compiled */
};

static void error_at(struct comp *c, int line, int col, const char *a, const char *b, const char *d)
{
    if (c->failed) {
        return;
    }
    c->failed = 1;
    sb_put(&c->err, "ligne ");
    sb_int(&c->err, line);
    sb_put(&c->err, ", colonne ");
    sb_int(&c->err, col);
    sb_put(&c->err, " : ");
    sb_put(&c->err, a);
    sb_put(&c->err, b);
    sb_put(&c->err, d);
}

static void error(struct comp *c, const char *a, const char *b, const char *d)
{
    error_at(c, c->tok.line, c->tok.col, a, b, d);
}

static int cur(struct comp *c, size_t ahead)
{
    return c->i + ahead < c->n ? (unsigned char)c->src[c->i + ahead] : -1;
}

/* Move over `bytes` bytes that form one character on the current line. */
static void advance(struct comp *c, size_t bytes)
{
    c->i += bytes;
    c->col++;
}

/* A letter, digit or '_' at the current position, accents folded to
 * ASCII (UTF-8 Latin-1 range). Returns the bytes used, 0 if none. */
static int word_char(struct comp *c, char *out)
{
    int ch = cur(c, 0);
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_') {
        *out = (char)ch;
        return 1;
    }
    if (ch == 0xC3) {
        int d = cur(c, 1);
        char m = 0;
        if (d >= 0x80 && d <= 0x85) m = 'A';
        else if (d == 0x87) m = 'C';
        else if (d >= 0x88 && d <= 0x8B) m = 'E';
        else if (d >= 0x8C && d <= 0x8F) m = 'I';
        else if (d >= 0x92 && d <= 0x96) m = 'O';
        else if (d >= 0x99 && d <= 0x9C) m = 'U';
        else if (d >= 0xA0 && d <= 0xA5) m = 'a';
        else if (d == 0xA7) m = 'c';
        else if (d >= 0xA8 && d <= 0xAB) m = 'e';
        else if (d >= 0xAC && d <= 0xAF) m = 'i';
        else if (d >= 0xB2 && d <= 0xB6) m = 'o';
        else if (d >= 0xB9 && d <= 0xBC) m = 'u';
        if (m != 0) {
            *out = m;
            return 2;
        }
    }
    return 0;
}

static void read_word(struct comp *c, char *name, char *lower)
{
    int len = 0;
    char ch;
    int used;
    while ((used = word_char(c, &ch)) > 0) {
        if (len == NAME_LEN - 1) {
            error(c, "nom trop long", NULL, NULL);
            return;
        }
        name[len] = ch;
        lower[len] = (ch >= 'A' && ch <= 'Z') ? (char)(ch - 'A' + 'a') : ch;
        len++;
        advance(c, (size_t)used);
    }
    name[len] = lower[len] = '\0';
}

static void next(struct comp *c)
{
    struct token *t = &c->tok;
    c->prev_line = t->line;
    if (c->failed) {
        t->kind = T_EOF;
        return;
    }
    for (;;) {
        int ch = cur(c, 0);
        if (ch == ' ' || ch == '\t' || ch == '\r') {
            advance(c, 1);
        } else if (ch == '\n') {
            c->i++;
            c->line++;
            c->col = 1;
        } else if (ch == '/' && cur(c, 1) == '/') {
            while (cur(c, 0) != -1 && cur(c, 0) != '\n') {
                c->i++;
            }
        } else {
            break;
        }
    }
    t->line = c->line;
    t->col = c->col;
    t->str = NULL;
    int ch = cur(c, 0);
    if (ch == -1) {
        t->kind = T_EOF;
        return;
    }
    if (ch >= '0' && ch <= '9') {
        u64 v = 0;
        while (cur(c, 0) >= '0' && cur(c, 0) <= '9') {
            v = v * 10 + (u64)(cur(c, 0) - '0');
            if (v > 9223372036854775807ull) {
                error(c, "nombre trop grand", NULL, NULL);
                t->kind = T_EOF;
                return;
            }
            advance(c, 1);
        }
        t->kind = T_INT;
        t->ival = (i64)v;
        return;
    }
    char dummy;
    if (word_char(c, &dummy) > 0) {
        read_word(c, t->name, t->lower);
        /* jusqu'a (also with a typographic apostrophe) */
        if (same_text(t->lower, "jusqu")) {
            size_t apos = cur(c, 0) == '\'' ? 1 : (cur(c, 0) == 0xE2 && cur(c, 1) == 0x80 && cur(c, 2) == 0x99 ? 3 : 0);
            if (apos > 0) {
                advance(c, apos);
                char n2[NAME_LEN], l2[NAME_LEN];
                read_word(c, n2, l2);
                if (same_text(l2, "a")) {
                    t->kind = K_JUSQUA;
                    return;
                }
            }
            error(c, "'jusqu'a' attendu", NULL, NULL);
            t->kind = T_EOF;
            return;
        }
        t->kind = T_IDENT;
        for (size_t k = 0; k < sizeof keywords / sizeof keywords[0]; k++) {
            if (same_text(t->lower, keywords[k].word)) {
                t->kind = keywords[k].kind;
                break;
            }
        }
        return;
    }
    if (ch == '"') {
        char buf[STR_LIT_MAX];
        int len = 0;
        advance(c, 1);
        for (;;) {
            int s = cur(c, 0);
            if (s == -1 || s == '\n') {
                error(c, "chaine non terminee", NULL, NULL);
                t->kind = T_EOF;
                return;
            }
            advance(c, 1);
            if (s == '"') {
                break;
            }
            if (s == '\\') {
                int e = cur(c, 0);
                advance(c, 1);
                s = e == 'n' ? '\n' : e == 't' ? '\t' : e;
            }
            if (len == STR_LIT_MAX) {
                error(c, "chaine trop longue", NULL, NULL);
                t->kind = T_EOF;
                return;
            }
            buf[len++] = (char)s;
        }
        t->kind = T_STR;
        t->str = str_new(buf, len);
        if (t->str == NULL) {
            error(c, "memoire epuisee", NULL, NULL);
            t->kind = T_EOF;
        }
        return;
    }
    if (ch == 0xE2 && cur(c, 1) == 0x86 && cur(c, 2) == 0x90) { /* the arrow sign */
        advance(c, 3);
        t->kind = T_ASSIGN;
        return;
    }
    int nx = cur(c, 1);
    struct {
        char a, b;
        int kind;
    } two[] = { { '<', '-', T_ASSIGN }, { ':', '=', T_ASSIGN }, { '<', '=', T_LE }, { '<', '>', T_NE }, { '>', '=', T_GE } };
    for (size_t k = 0; k < sizeof two / sizeof two[0]; k++) {
        if (ch == two[k].a && nx == two[k].b) {
            advance(c, 1);
            advance(c, 1);
            t->kind = two[k].kind;
            return;
        }
    }
    static const char singles[] = "()[],:+-*/=<>";
    static const int kinds[] = { T_LP, T_RP, T_LB, T_RB, T_COMMA, T_COLON, T_PLUS, T_MINUS, T_STAR, T_SLASH, T_EQ, T_LT, T_GT };
    for (int k = 0; singles[k] != '\0'; k++) {
        if (ch == singles[k]) {
            advance(c, 1);
            t->kind = kinds[k];
            return;
        }
    }
    error(c, "caractere inattendu", NULL, NULL);
    t->kind = T_EOF;
}

/* ---- Emission ------------------------------------------------------- */

static void emit(struct comp *c, int byte)
{
    struct hl_program *p = c->p;
    if (c->failed) {
        return;
    }
    if (p->len == p->cap) {
        uint32_t cap = p->cap != 0 ? p->cap * 2 : 4096;
        uint8_t *code = hl_alloc(cap);
        uint32_t *lines = hl_alloc(cap * sizeof *lines);
        if (code == NULL || lines == NULL) {
            error(c, "memoire epuisee", NULL, NULL);
            return;
        }
        copy_bytes(code, p->code, p->len);
        copy_bytes(lines, p->lines, p->len * sizeof *lines);
        p->code = code;
        p->lines = lines;
        p->cap = cap;
    }
    p->code[p->len] = (uint8_t)byte;
    p->lines[p->len] = (uint32_t)c->prev_line;
    p->len++;
}

static void emit_u32(struct comp *c, uint32_t v)
{
    for (int k = 0; k < 4; k++) {
        emit(c, (int)(v >> (8 * k) & 0xFF));
    }
}

static void emit_i64(struct comp *c, i64 v)
{
    for (int k = 0; k < 8; k++) {
        emit(c, (int)((u64)v >> (8 * k) & 0xFF));
    }
}

static void emit_op_u32(struct comp *c, int op, uint32_t v)
{
    emit(c, op);
    emit_u32(c, v);
}

/* Emit a jump with a target to fill in later; returns where to patch. */
static uint32_t emit_jump(struct comp *c, int op)
{
    emit(c, op);
    uint32_t at = c->p->len;
    emit_u32(c, 0);
    return at;
}

static void patch(struct comp *c, uint32_t at, uint32_t target)
{
    if (c->failed) {
        return;
    }
    for (int k = 0; k < 4; k++) {
        c->p->code[at + (uint32_t)k] = (uint8_t)(target >> (8 * k) & 0xFF);
    }
}

/* ---- Parser helpers ------------------------------------------------- */

static int accept(struct comp *c, int kind)
{
    if (c->tok.kind == kind) {
        next(c);
        return 1;
    }
    return 0;
}

static void expect(struct comp *c, int kind, const char *what)
{
    if (!accept(c, kind)) {
        error(c, "'", what, "' attendu");
    }
}

/* Contextual words (de, a, pas, que) are plain identifiers. */
static int is_word(struct comp *c, const char *w)
{
    return c->tok.kind == T_IDENT && same_text(c->tok.lower, w);
}

static void expect_word(struct comp *c, const char *w)
{
    if (is_word(c, w)) {
        next(c);
    } else {
        error(c, "'", w, "' attendu");
    }
}

static struct var *find_var(struct comp *c, const char *name)
{
    for (int k = 0; k < c->nvars; k++) {
        if (same_text(c->vars[k].name, name)) {
            return &c->vars[k];
        }
    }
    return NULL;
}

static int find_func(struct comp *c, const char *name)
{
    for (int k = 0; k < c->p->nfuncs; k++) {
        if (same_text(c->p->funcs[k].name, name)) {
            return k;
        }
    }
    return -1;
}

static void type_error(struct comp *c, int line, int col, const char *what, int want, int got)
{
    if (c->failed) {
        return;
    }
    char msg[128];
    struct sbuf b = { msg, sizeof msg, 0 };
    sb_put(&b, what);
    sb_put(&b, " : ");
    sb_put(&b, type_name(want));
    sb_put(&b, " attendu, ");
    sb_put(&b, type_name(got));
    sb_put(&b, " trouve");
    error_at(c, line, col, msg, NULL, NULL);
}

/* ---- Expressions ---------------------------------------------------- */

static int expression(struct comp *c);

/* Parse an expression that must have type `want`. */
static void expression_of(struct comp *c, int want, const char *what)
{
    int line = c->tok.line, col = c->tok.col;
    int t = expression(c);
    if (t != want && t != TY_NONE) {
        type_error(c, line, col, what, want, t);
    }
}

static int call(struct comp *c, int f, int line, int col)
{
    struct hl_func *fn = &c->p->funcs[f];
    expect(c, T_LP, "(");
    int n = 0;
    if (c->tok.kind != T_RP) {
        do {
            int al = c->tok.line, ac = c->tok.col;
            int t = expression(c);
            if (n < fn->nparams && t != fn->ptypes[n] && t != TY_NONE) {
                type_error(c, al, ac, "argument", fn->ptypes[n], t);
            }
            n++;
        } while (accept(c, T_COMMA));
    }
    expect(c, T_RP, ")");
    if (n != fn->nparams && !c->failed) {
        char want[24];
        int_text(fn->nparams, want);
        error_at(c, line, col, "mauvais nombre d'arguments pour ", fn->name, "");
        sb_put(&c->err, " (");
        sb_put(&c->err, want);
        sb_put(&c->err, " attendus)");
    }
    emit_op_u32(c, OP_CALL, (uint32_t)f);
    return fn->ret;
}

static int builtin1(struct comp *c, int op, int arg, int result, const char *what)
{
    next(c);
    expect(c, T_LP, "(");
    expression_of(c, arg, what);
    expect(c, T_RP, ")");
    emit(c, op);
    return result;
}

static int primary(struct comp *c)
{
    struct token t = c->tok;
    switch (t.kind) {
    case T_INT:
        next(c);
        emit(c, OP_PUSH);
        emit_i64(c, t.ival);
        return TY_INT;
    case T_STR:
        next(c);
        emit(c, OP_PUSH);
        emit_i64(c, (i64)(intptr_t)t.str);
        return TY_STR;
    case K_VRAI:
    case K_FAUX:
        next(c);
        emit(c, OP_PUSH);
        emit_i64(c, t.kind == K_VRAI);
        return TY_BOOL;
    case T_LP: {
        next(c);
        int ty = expression(c);
        expect(c, T_RP, ")");
        return ty;
    }
    case K_LIRE:
        next(c);
        expect(c, T_LP, "(");
        expect(c, T_RP, ")");
        emit(c, OP_READ);
        return TY_STR;
    case K_ENTIER:
        return builtin1(c, OP_TOINT, TY_STR, TY_INT, "entier()");
    case K_CHAINE:
        return builtin1(c, OP_TOSTR, TY_INT, TY_STR, "chaine()");
    case K_LONGUEUR:
        return builtin1(c, OP_LEN, TY_STR, TY_INT, "longueur()");
    case T_IDENT: {
        next(c);
        struct var *v = find_var(c, t.name);
        if (v != NULL) {
            if (v->len > 0) {
                expect(c, T_LB, "[");
                expression_of(c, TY_INT, "indice");
                expect(c, T_RB, "]");
                emit_op_u32(c, OP_ALOAD, (uint32_t)v->slot);
                emit_u32(c, (uint32_t)v->len);
                return TY_INT;
            }
            emit_op_u32(c, OP_LOAD, (uint32_t)v->slot);
            return v->type;
        }
        int f = find_func(c, t.name);
        if (f >= 0) {
            int r = call(c, f, t.line, t.col);
            if (r == TY_NONE) {
                error_at(c, t.line, t.col, "la procedure '", t.name, "' ne renvoie pas de valeur");
            }
            return r;
        }
        error_at(c, t.line, t.col, "nom inconnu '", t.name, "'");
        return TY_NONE;
    }
    default:
        error(c, "expression attendue", NULL, NULL);
        return TY_NONE;
    }
}

static int unary(struct comp *c)
{
    if (c->tok.kind == T_MINUS) {
        int line = c->tok.line, col = c->tok.col;
        next(c);
        int t = unary(c);
        if (t != TY_INT && t != TY_NONE) {
            type_error(c, line, col, "signe -", TY_INT, t);
        }
        emit(c, OP_NEG);
        return TY_INT;
    }
    return primary(c);
}

static int binary_int(struct comp *c, int left, int right, int line, int col, const char *what)
{
    if (left != TY_NONE && left != TY_INT) {
        type_error(c, line, col, what, TY_INT, left);
    } else if (right != TY_NONE && right != TY_INT) {
        type_error(c, line, col, what, TY_INT, right);
    }
    return TY_INT;
}

static int term(struct comp *c)
{
    int t = unary(c);
    for (;;) {
        int k = c->tok.kind, line = c->tok.line, col = c->tok.col;
        int op = k == T_STAR ? OP_MUL : k == T_SLASH ? OP_DIV : k == K_MOD ? OP_MOD : -1;
        if (op < 0) {
            return t;
        }
        next(c);
        int r = unary(c);
        t = binary_int(c, t, r, line, col, "operation");
        emit(c, op);
    }
}

static int sum(struct comp *c)
{
    int t = term(c);
    for (;;) {
        int k = c->tok.kind, line = c->tok.line, col = c->tok.col;
        if (k != T_PLUS && k != T_MINUS) {
            return t;
        }
        next(c);
        int r = term(c);
        if (k == T_PLUS && t == TY_STR && r == TY_STR) {
            emit(c, OP_CONCAT);
            continue;
        }
        if (k == T_PLUS && (t == TY_STR || r == TY_STR) && t != TY_NONE && r != TY_NONE) {
            error_at(c, line, col, "pour coller un nombre a une chaine, utilisez chaine(nombre)", NULL, NULL);
        }
        t = binary_int(c, t, r, line, col, "operation");
        emit(c, k == T_PLUS ? OP_ADD : OP_SUB);
    }
}

static int comparison(struct comp *c)
{
    int t = sum(c);
    int k = c->tok.kind, line = c->tok.line, col = c->tok.col;
    static const int toks[] = { T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE };
    static const int ops[] = { OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE };
    for (int i = 0; i < 6; i++) {
        if (k != toks[i]) {
            continue;
        }
        next(c);
        int r = sum(c);
        if (t != TY_NONE && r != TY_NONE && t != r) {
            type_error(c, line, col, "comparaison", t, r);
        } else if (t == TY_STR) {
            if (i > 1) {
                error_at(c, line, col, "les chaines se comparent seulement avec = et <>", NULL, NULL);
            }
            emit(c, i == 0 ? OP_SEQ : OP_SNE);
            return TY_BOOL;
        } else if (t == TY_BOOL && i > 1) {
            error_at(c, line, col, "les booleens se comparent seulement avec = et <>", NULL, NULL);
        }
        emit(c, ops[i]);
        return TY_BOOL;
    }
    return t;
}

static int negation(struct comp *c)
{
    if (c->tok.kind == K_NON) {
        int line = c->tok.line, col = c->tok.col;
        next(c);
        int t = negation(c);
        if (t != TY_BOOL && t != TY_NONE) {
            type_error(c, line, col, "non", TY_BOOL, t);
        }
        emit(c, OP_NOT);
        return TY_BOOL;
    }
    return comparison(c);
}

static int logic(struct comp *c, int kind, int op, int (*operand)(struct comp *), const char *what)
{
    int t = operand(c);
    while (c->tok.kind == kind) {
        int line = c->tok.line, col = c->tok.col;
        next(c);
        int r = operand(c);
        if (t != TY_NONE && t != TY_BOOL) {
            type_error(c, line, col, what, TY_BOOL, t);
        } else if (r != TY_NONE && r != TY_BOOL) {
            type_error(c, line, col, what, TY_BOOL, r);
        }
        emit(c, op);
        t = TY_BOOL;
    }
    return t;
}

static int conjunction(struct comp *c)
{
    return logic(c, K_ET, OP_AND, negation, "et");
}

static int expression(struct comp *c)
{
    return logic(c, K_OU, OP_OR, conjunction, "ou");
}

/* ---- Statements ----------------------------------------------------- */

static void block(struct comp *c);

static int block_end(int kind)
{
    return kind == K_FIN || kind == K_SINON || kind == K_JUSQUA || kind == T_EOF;
}

static void end_of(struct comp *c, int kind, const char *word)
{
    expect(c, K_FIN, "fin");
    expect(c, kind, word);
}

static void statement_if(struct comp *c)
{
    uint32_t ends[MAX_PATCHES];
    int nends = 0;
    next(c);
    expression_of(c, TY_BOOL, "condition");
    expect(c, K_ALORS, "alors");
    uint32_t skip = emit_jump(c, OP_JZ);
    int pending = 1;
    block(c);
    while (!c->failed && c->tok.kind == K_SINON) {
        next(c);
        if (nends < MAX_PATCHES) {
            ends[nends++] = emit_jump(c, OP_JMP);
        }
        patch(c, skip, c->p->len);
        pending = 0;
        if (accept(c, K_SI)) {
            expression_of(c, TY_BOOL, "condition");
            expect(c, K_ALORS, "alors");
            skip = emit_jump(c, OP_JZ);
            pending = 1;
            block(c);
        } else {
            block(c);
            break;
        }
    }
    if (pending) {
        patch(c, skip, c->p->len);
    }
    for (int k = 0; k < nends; k++) {
        patch(c, ends[k], c->p->len);
    }
    end_of(c, K_SI, "si");
}

static void statement_while(struct comp *c)
{
    next(c);
    expect_word(c, "que");
    uint32_t top = c->p->len;
    expression_of(c, TY_BOOL, "condition");
    expect(c, K_FAIRE, "faire");
    uint32_t out = emit_jump(c, OP_JZ);
    block(c);
    emit_op_u32(c, OP_JMP, top);
    patch(c, out, c->p->len);
    expect(c, K_FIN, "fin");
    expect(c, K_TANT, "tant");
    expect_word(c, "que");
}

static void statement_for(struct comp *c)
{
    next(c);
    struct token t = c->tok;
    expect(c, T_IDENT, "variable");
    struct var *v = find_var(c, t.name);
    if (v == NULL || v->type != TY_INT || v->len > 0) {
        error_at(c, t.line, t.col, "la variable de boucle '", t.name, "' doit etre un entier declare");
        return;
    }
    expect_word(c, "de");
    expression_of(c, TY_INT, "debut de boucle");
    emit_op_u32(c, OP_STORE, (uint32_t)v->slot);
    expect_word(c, "a");
    expression_of(c, TY_INT, "fin de boucle");
    int limit = c->nslots++; /* hidden local holding the limit */
    emit_op_u32(c, OP_STORE, (uint32_t)limit);
    i64 step = 1;
    if (is_word(c, "pas")) {
        next(c);
        int neg = accept(c, T_MINUS);
        if (c->tok.kind != T_INT || c->tok.ival == 0) {
            error(c, "le pas doit etre un nombre entier non nul", NULL, NULL);
            return;
        }
        step = neg ? -c->tok.ival : c->tok.ival;
        next(c);
    }
    expect(c, K_FAIRE, "faire");
    uint32_t top = c->p->len;
    emit_op_u32(c, OP_LOAD, (uint32_t)v->slot);
    emit_op_u32(c, OP_LOAD, (uint32_t)limit);
    emit(c, step > 0 ? OP_LE : OP_GE);
    uint32_t out = emit_jump(c, OP_JZ);
    block(c);
    emit_op_u32(c, OP_LOAD, (uint32_t)v->slot);
    emit(c, OP_PUSH);
    emit_i64(c, step);
    emit(c, OP_ADD);
    emit_op_u32(c, OP_STORE, (uint32_t)v->slot);
    emit_op_u32(c, OP_JMP, top);
    patch(c, out, c->p->len);
    end_of(c, K_POUR, "pour");
}

static void statement_repeat(struct comp *c)
{
    next(c);
    uint32_t top = c->p->len;
    block(c);
    expect(c, K_JUSQUA, "jusqu'a");
    expression_of(c, TY_BOOL, "condition");
    emit_op_u32(c, OP_JZ, top);
}

static void statement_write(struct comp *c)
{
    next(c);
    expect(c, T_LP, "(");
    if (c->tok.kind != T_RP) {
        do {
            int t = expression(c);
            emit(c, OP_PRINT);
            emit(c, t);
        } while (accept(c, T_COMMA));
    }
    expect(c, T_RP, ")");
    emit(c, OP_PRINTNL);
}

static void statement(struct comp *c)
{
    struct token t = c->tok;
    switch (t.kind) {
    case K_SI:
        statement_if(c);
        return;
    case K_TANT:
        statement_while(c);
        return;
    case K_POUR:
        statement_for(c);
        return;
    case K_REPETER:
        statement_repeat(c);
        return;
    case K_ECRIRE:
        statement_write(c);
        return;
    case K_RETOURNER: {
        next(c);
        int want = c->p->funcs[c->func].ret;
        if (want == TY_NONE) {
            emit(c, OP_RET);
        } else {
            expression_of(c, want, "valeur retournee");
            emit(c, OP_RETV);
        }
        return;
    }
    case T_IDENT: {
        next(c);
        struct var *v = find_var(c, t.name);
        if (v != NULL) {
            if (v->len > 0) {
                expect(c, T_LB, "[");
                expression_of(c, TY_INT, "indice");
                expect(c, T_RB, "]");
                expect(c, T_ASSIGN, "<-");
                expression_of(c, TY_INT, "affectation");
                emit_op_u32(c, OP_ASTORE, (uint32_t)v->slot);
                emit_u32(c, (uint32_t)v->len);
                return;
            }
            expect(c, T_ASSIGN, "<-");
            int line = c->tok.line, col = c->tok.col;
            int ty = expression(c);
            if (ty != v->type && ty != TY_NONE) {
                type_error(c, line, col, "affectation", v->type, ty);
            }
            emit_op_u32(c, OP_STORE, (uint32_t)v->slot);
            return;
        }
        int f = find_func(c, t.name);
        if (f >= 0) {
            if (call(c, f, t.line, t.col) != TY_NONE) {
                emit(c, OP_POP); /* value not used */
            }
            return;
        }
        error_at(c, t.line, t.col, "nom inconnu '", t.name, "'");
        return;
    }
    default:
        error(c, "instruction attendue", NULL, NULL);
    }
}

static void block(struct comp *c)
{
    while (!c->failed && !block_end(c->tok.kind)) {
        statement(c);
    }
}

/* ---- Declarations --------------------------------------------------- */

static int parse_type(struct comp *c, int *len)
{
    *len = 0;
    switch (c->tok.kind) {
    case K_ENTIER: next(c); return TY_INT;
    case K_BOOLEEN: next(c); return TY_BOOL;
    case K_CHAINE: next(c); return TY_STR;
    case K_TABLEAU:
        next(c);
        expect(c, T_LB, "[");
        if (c->tok.kind != T_INT || c->tok.ival < 1 || c->tok.ival > 4096) {
            error(c, "taille de tableau attendue (1 a 4096)", NULL, NULL);
            return TY_NONE;
        }
        *len = (int)c->tok.ival;
        next(c);
        expect(c, T_RB, "]");
        expect_word(c, "de");
        expect(c, K_ENTIER, "entier");
        return TY_INT;
    default:
        error(c, "type attendu (entier, booleen, chaine, tableau)", NULL, NULL);
        return TY_NONE;
    }
}

static struct var *declare(struct comp *c, struct token *t)
{
    if (find_var(c, t->name) != NULL) {
        error_at(c, t->line, t->col, "'", t->name, "' est deja declaree");
        return NULL;
    }
    if (c->nvars == MAX_VARS) {
        error_at(c, t->line, t->col, "trop de variables", NULL, NULL);
        return NULL;
    }
    struct var *v = &c->vars[c->nvars++];
    copy_bytes(v->name, t->name, NAME_LEN);
    return v;
}

static void variables(struct comp *c)
{
    if (!accept(c, K_VARIABLES)) {
        return;
    }
    while (!c->failed && c->tok.kind == T_IDENT) {
        struct token names[16];
        int n = 0;
        do {
            if (n < 16) {
                names[n++] = c->tok;
            }
            expect(c, T_IDENT, "nom de variable");
        } while (accept(c, T_COMMA));
        expect(c, T_COLON, ":");
        int len;
        int ty = parse_type(c, &len);
        for (int k = 0; k < n && !c->failed; k++) {
            struct var *v = declare(c, &names[k]);
            if (v != NULL) {
                v->type = ty;
                v->len = len;
                v->slot = c->nslots;
                c->nslots += len > 0 ? len : 1;
            }
        }
    }
}

static int new_func(struct comp *c, struct token *name)
{
    if (find_func(c, name->name) >= 0) {
        error_at(c, name->line, name->col, "'", name->name, "' est deja definie");
        return -1;
    }
    if (c->p->nfuncs == MAX_FUNCS) {
        error_at(c, name->line, name->col, "trop de fonctions", NULL, NULL);
        return -1;
    }
    int f = c->p->nfuncs++;
    copy_bytes(c->p->funcs[f].name, name->name, NAME_LEN);
    return f;
}

static void function(struct comp *c)
{
    int is_func = c->tok.kind == K_FONCTION;
    next(c);
    struct token name = c->tok;
    expect(c, T_IDENT, "nom");
    int f = new_func(c, &name);
    if (f < 0) {
        return;
    }
    struct hl_func *fn = &c->p->funcs[f];
    c->func = f;
    c->nvars = 0;
    c->nslots = 0;
    expect(c, T_LP, "(");
    if (c->tok.kind != T_RP) {
        do {
            struct token pn = c->tok;
            expect(c, T_IDENT, "nom de parametre");
            expect(c, T_COLON, ":");
            int len;
            int ty = parse_type(c, &len);
            if (len > 0) {
                error_at(c, pn.line, pn.col, "un tableau ne peut pas etre un parametre", NULL, NULL);
            }
            if (fn->nparams == MAX_PARAMS) {
                error_at(c, pn.line, pn.col, "trop de parametres", NULL, NULL);
            }
            struct var *v = c->failed ? NULL : declare(c, &pn);
            if (v != NULL) {
                v->type = ty;
                v->slot = c->nslots++;
                fn->ptypes[fn->nparams++] = ty;
            }
        } while (accept(c, T_COMMA));
    }
    expect(c, T_RP, ")");
    if (is_func) {
        expect(c, T_COLON, ":");
        int len;
        fn->ret = parse_type(c, &len);
    }
    variables(c);
    expect(c, K_DEBUT, "debut");
    fn->entry = c->p->len;
    block(c);
    expect(c, K_FIN, "fin");
    if (is_func) {
        emit_op_u32(c, OP_NORET, (uint32_t)f);
    } else {
        emit(c, OP_RET);
    }
    fn->nlocals = c->nslots;
}

static void program(struct comp *c)
{
    expect(c, K_ALGORITHME, "algorithme");
    expect(c, T_IDENT, "nom de l'algorithme");
    while (!c->failed && (c->tok.kind == K_FONCTION || c->tok.kind == K_PROCEDURE)) {
        function(c);
    }
    struct token main_name = { .name = "(principal)", .line = c->tok.line, .col = c->tok.col };
    int f = new_func(c, &main_name);
    if (f < 0) {
        return;
    }
    c->func = f;
    c->nvars = 0;
    c->nslots = 0;
    variables(c);
    expect(c, K_DEBUT, "debut");
    c->p->funcs[f].entry = c->p->len;
    block(c);
    expect(c, K_FIN, "fin");
    emit(c, OP_HALT);
    c->p->funcs[f].nlocals = c->nslots;
    c->p->main_func = f;
    if (!c->failed && c->tok.kind != T_EOF) {
        error(c, "texte apres la fin de l'algorithme", NULL, NULL);
    }
}

int hl_compile(const char *src, size_t len, struct hl_program **out, char *err, size_t errlen)
{
    struct comp *c = hl_alloc(sizeof *c);
    struct hl_program *p = hl_alloc(sizeof *p);
    struct sbuf e = { err, errlen, 0 };
    if (c == NULL || p == NULL) {
        sb_put(&e, "memoire epuisee");
        return -1;
    }
    c->src = src;
    c->n = len;
    c->line = 1;
    c->col = 1;
    c->p = p;
    c->err = e;
    c->tok.line = 1;
    next(c);
    program(c);
    if (c->failed) {
        return -1;
    }
    *out = p;
    return 0;
}

/* ---- HVM ------------------------------------------------------------ */

struct frame {
    uint32_t ret_pc;
    int fp;
};

static char outbuf[256];
static size_t outlen;

static void out_flush(void)
{
    if (outlen > 0) {
        hl_output(outbuf, outlen);
        outlen = 0;
    }
}

static void out_bytes(const char *s, size_t n)
{
    for (size_t k = 0; k < n; k++) {
        if (outlen == sizeof outbuf) {
            out_flush();
        }
        outbuf[outlen++] = s[k];
    }
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static i64 rd64(const uint8_t *p)
{
    u64 v = 0;
    for (int k = 7; k >= 0; k--) {
        v = v << 8 | p[k];
    }
    return (i64)v;
}

static i64 slen(i64 v)
{
    return v == 0 ? 0 : ((struct hl_str *)(intptr_t)v)->len;
}

static const char *sdata(i64 v)
{
    return v == 0 ? "" : ((struct hl_str *)(intptr_t)v)->d;
}

static i64 stack[STACK_SIZE];
static struct frame frames[MAX_DEPTH];

int hl_run(struct hl_program *p, char *err, size_t errlen)
{
    struct sbuf e = { err, errlen, 0 };
    const char *why = NULL;
    const char *why2 = NULL;
    char tmp[256];
    const uint8_t *code = p->code;
    struct hl_func *mainf = &p->funcs[p->main_func];
    uint32_t pc = mainf->entry, at = pc;
    int sp = mainf->nlocals, fp = 0, depth = 0;
    for (int k = 0; k < sp; k++) {
        stack[k] = 0;
    }
    outlen = 0;

#define NEED(n) do { if (sp + (n) > STACK_SIZE) { why = "pile pleine (recursion trop profonde ?)"; goto fail; } } while (0)
#define POP() (stack[--sp])
#define PUSH(v) do { NEED(1); stack[sp++] = (v); } while (0)

    for (;;) {
        at = pc;
        int op = code[pc++];
        switch (op) {
        case OP_HALT:
            out_flush();
            return 0;
        case OP_PUSH:
            PUSH(rd64(code + pc));
            pc += 8;
            break;
        case OP_LOAD:
            PUSH(stack[fp + (int)rd32(code + pc)]);
            pc += 4;
            break;
        case OP_STORE:
            stack[fp + (int)rd32(code + pc)] = POP();
            pc += 4;
            break;
        case OP_ALOAD:
        case OP_ASTORE: {
            int slot = (int)rd32(code + pc), len = (int)rd32(code + pc + 4);
            pc += 8;
            i64 value = op == OP_ASTORE ? POP() : 0;
            i64 index = POP();
            if (index < 1 || index > len) {
                int_text(index, tmp);
                why = "indice hors du tableau : ";
                why2 = tmp;
                goto fail;
            }
            if (op == OP_ASTORE) {
                stack[fp + slot + (int)index - 1] = value;
            } else {
                PUSH(stack[fp + slot + (int)index - 1]);
            }
            break;
        }
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
        case OP_EQ: case OP_NE: case OP_LT: case OP_LE: case OP_GT: case OP_GE:
        case OP_AND: case OP_OR: {
            i64 b = POP(), a = POP(), r = 0;
            switch (op) {
            case OP_ADD: r = (i64)((u64)a + (u64)b); break;
            case OP_SUB: r = (i64)((u64)a - (u64)b); break;
            case OP_MUL: r = (i64)((u64)a * (u64)b); break;
            case OP_DIV:
            case OP_MOD:
                if (b == 0) {
                    why = "division par zero";
                    goto fail;
                }
                if (b == -1) {
                    r = op == OP_DIV ? (i64)((u64)0 - (u64)a) : 0;
                } else {
                    r = op == OP_DIV ? a / b : a % b;
                }
                break;
            case OP_EQ: r = a == b; break;
            case OP_NE: r = a != b; break;
            case OP_LT: r = a < b; break;
            case OP_LE: r = a <= b; break;
            case OP_GT: r = a > b; break;
            case OP_GE: r = a >= b; break;
            case OP_AND: r = a && b; break;
            case OP_OR: r = a || b; break;
            }
            PUSH(r);
            break;
        }
        case OP_NEG: {
            i64 a = POP();
            PUSH((i64)((u64)0 - (u64)a));
            break;
        }
        case OP_NOT: {
            i64 a = POP();
            PUSH(!a);
            break;
        }
        case OP_SEQ:
        case OP_SNE: {
            i64 b = POP(), a = POP();
            int same = slen(a) == slen(b);
            const char *x = sdata(a), *y = sdata(b);
            for (i64 k = 0; same && k < slen(a); k++) {
                same = x[k] == y[k];
            }
            PUSH(op == OP_SEQ ? same : !same);
            break;
        }
        case OP_CONCAT: {
            i64 b = POP(), a = POP();
            struct hl_str *r = hl_alloc(sizeof *r + (size_t)(slen(a) + slen(b)) + 1);
            if (r == NULL) {
                why = "memoire epuisee";
                goto fail;
            }
            r->len = slen(a) + slen(b);
            copy_bytes(r->d, sdata(a), (size_t)slen(a));
            copy_bytes(r->d + slen(a), sdata(b), (size_t)slen(b));
            PUSH((i64)(intptr_t)r);
            break;
        }
        case OP_JMP:
            pc = rd32(code + pc);
            break;
        case OP_JZ: {
            i64 a = POP();
            pc = a == 0 ? rd32(code + pc) : pc + 4;
            break;
        }
        case OP_CALL: {
            struct hl_func *fn = &p->funcs[rd32(code + pc)];
            pc += 4;
            if (depth == MAX_DEPTH) {
                why = "trop d'appels imbriques (recursion infinie ?)";
                goto fail;
            }
            int nfp = sp - fn->nparams;
            NEED(fn->nlocals - fn->nparams + 64);
            for (int k = fn->nparams; k < fn->nlocals; k++) {
                stack[nfp + k] = 0;
            }
            frames[depth++] = (struct frame){ pc, fp };
            fp = nfp;
            sp = nfp + fn->nlocals;
            pc = fn->entry;
            break;
        }
        case OP_RET:
        case OP_RETV: {
            i64 v = op == OP_RETV ? POP() : 0;
            sp = fp;
            depth--;
            pc = frames[depth].ret_pc;
            fp = frames[depth].fp;
            if (op == OP_RETV) {
                PUSH(v);
            }
            break;
        }
        case OP_NORET:
            why = "la fonction s'est terminee sans retourner de valeur : ";
            why2 = p->funcs[rd32(code + pc)].name;
            goto fail;
        case OP_POP:
            sp--;
            break;
        case OP_PRINT: {
            int ty = code[pc++];
            i64 v = POP();
            if (ty == TY_STR) {
                out_bytes(sdata(v), (size_t)slen(v));
            } else if (ty == TY_BOOL) {
                out_bytes(v ? "vrai" : "faux", 4);
            } else {
                int n = int_text(v, tmp);
                out_bytes(tmp, (size_t)n);
            }
            break;
        }
        case OP_PRINTNL:
            out_bytes("\n", 1);
            out_flush();
            break;
        case OP_READ: {
            out_flush();
            long n = hl_input_line(tmp, sizeof tmp);
            if (n < 0) {
                n = 0;
            }
            while (n > 0 && (tmp[n - 1] == '\n' || tmp[n - 1] == '\r')) {
                n--;
            }
            struct hl_str *s = str_new(tmp, n);
            if (s == NULL) {
                why = "memoire epuisee";
                goto fail;
            }
            PUSH((i64)(intptr_t)s);
            break;
        }
        case OP_TOINT: {
            i64 v = POP();
            const char *s = sdata(v);
            i64 n = slen(v), k = 0;
            int neg = 0;
            while (k < n && s[k] == ' ') {
                k++;
            }
            if (k < n && (s[k] == '-' || s[k] == '+')) {
                neg = s[k] == '-';
                k++;
            }
            u64 r = 0;
            int digits = 0;
            for (; k < n && s[k] >= '0' && s[k] <= '9'; k++, digits++) {
                r = r * 10 + (u64)(s[k] - '0');
                if (r > 9223372036854775807ull) {
                    digits = 0;
                    break;
                }
            }
            while (k < n && s[k] == ' ') {
                k++;
            }
            if (digits == 0 || k != n) {
                why = "ce texte n'est pas un nombre entier : ";
                why2 = s;
                goto fail;
            }
            PUSH(neg ? -(i64)r : (i64)r);
            break;
        }
        case OP_TOSTR: {
            i64 v = POP();
            int n = int_text(v, tmp);
            struct hl_str *s = str_new(tmp, n);
            if (s == NULL) {
                why = "memoire epuisee";
                goto fail;
            }
            PUSH((i64)(intptr_t)s);
            break;
        }
        case OP_LEN: {
            i64 v = POP();
            PUSH(slen(v));
            break;
        }
        default:
            why = "instruction invalide";
            goto fail;
        }
    }
fail:
    out_flush();
    sb_put(&e, "erreur ligne ");
    sb_int(&e, p->lines[at]);
    sb_put(&e, " : ");
    sb_put(&e, why);
    sb_put(&e, why2);
    return 1;
#undef NEED
#undef POP
#undef PUSH
}
