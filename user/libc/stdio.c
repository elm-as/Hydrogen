/* hylibc: stdio. FILE is a thin wrapper around a Hydrogen file
 * descriptor (reads are not buffered; output is formatted in chunks). */
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <unistd.h>

#include "hy.h"

struct hy_file {
    int fd;
    int eof, err;
    int unget; /* -1 if none */
};

static FILE std_files[3] = { { 0, 0, 0, -1 }, { 1, 0, 0, -1 }, { 2, 0, 0, -1 } };
FILE *stdin = &std_files[0], *stdout = &std_files[1], *stderr = &std_files[2];

/* ---- Formatting ----------------------------------------------------- */

struct sink {
    char *buf;
    size_t cap, len; /* len counts every character, even past cap */
    FILE *file;      /* flush target when buf is full, or NULL */
};

static void sink_flush(struct sink *s)
{
    if (s->file != NULL && s->len > 0) {
        hy_write(s->file->fd, s->buf, s->len);
        s->len = 0;
    }
}

static int total; /* characters emitted by the current vformat */

static void put(struct sink *s, char c)
{
    total++;
    if (s->file != NULL) {
        if (s->len == s->cap) {
            sink_flush(s);
        }
        s->buf[s->len++] = c;
        return;
    }
    if (s->len + 1 < s->cap) {
        s->buf[s->len] = c;
    }
    s->len++;
}

static void pad(struct sink *s, int n, char c)
{
    while (n-- > 0) {
        put(s, c);
    }
}

static void put_number(struct sink *s, uint64_t v, int neg, unsigned base, int upper,
                       int width, int prec, int left, int zero, char sign)
{
    char digits[32];
    int n = 0;
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    if (v == 0 && prec != 0) {
        digits[n++] = '0';
    }
    while (v != 0) {
        digits[n++] = set[v % base];
        v /= base;
    }
    int zeros = prec > n ? prec - n : 0;
    char sg = neg ? '-' : sign;
    int len = n + zeros + (sg != 0);
    if (!left && !(zero && prec < 0)) {
        pad(s, width - len, ' ');
    }
    if (sg != 0) {
        put(s, sg);
    }
    if (!left && zero && prec < 0) {
        pad(s, width - len, '0');
    }
    pad(s, zeros, '0');
    while (n > 0) {
        put(s, digits[--n]);
    }
    if (left) {
        pad(s, width - len, ' ');
    }
}

static void put_double(struct sink *s, double d, int width, int prec, int left)
{
    char tmp[64];
    int n = 0;
    if (prec < 0) {
        prec = 6;
    }
    if (prec > 9) {
        prec = 9;
    }
    if (d < 0) {
        tmp[n++] = '-';
        d = -d;
    }
    uint64_t scale = 1;
    for (int i = 0; i < prec; i++) {
        scale *= 10;
    }
    double r = d * (double)scale + 0.5;
    uint64_t all = r < 1.8e19 ? (uint64_t)r : 0;
    uint64_t ip = all / scale, fp = all % scale;
    char d1[24];
    int k = 0;
    do {
        d1[k++] = (char)('0' + ip % 10);
        ip /= 10;
    } while (ip != 0);
    while (k > 0) {
        tmp[n++] = d1[--k];
    }
    if (prec > 0) {
        tmp[n++] = '.';
        for (int i = prec - 1; i >= 0; i--) {
            uint64_t p = 1;
            for (int j = 0; j < i; j++) {
                p *= 10;
            }
            tmp[n++] = (char)('0' + fp / p % 10);
        }
    }
    if (!left) {
        pad(s, width - n, ' ');
    }
    for (int i = 0; i < n; i++) {
        put(s, tmp[i]);
    }
    if (left) {
        pad(s, width - n, ' ');
    }
}

static int vformat(struct sink *s, const char *fmt, va_list ap)
{
    total = 0;
    for (; *fmt != '\0'; fmt++) {
        if (*fmt != '%') {
            put(s, *fmt);
            continue;
        }
        fmt++;
        int left = 0, zero = 0, width = 0, prec = -1, lng = 0, alt = 0;
        char sign = 0;
        for (;; fmt++) {
            if (*fmt == '-') {
                left = 1;
            } else if (*fmt == '0') {
                zero = 1;
            } else if (*fmt == '+') {
                sign = '+';
            } else if (*fmt == ' ') {
                sign = sign != 0 ? sign : ' ';
            } else if (*fmt == '#') {
                alt = 1;
            } else {
                break;
            }
        }
        if (*fmt == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                left = 1;
                width = -width;
            }
            fmt++;
        }
        while (isdigit((unsigned char)*fmt)) {
            width = width * 10 + (*fmt++ - '0');
        }
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') {
                prec = va_arg(ap, int);
                fmt++;
            }
            while (isdigit((unsigned char)*fmt)) {
                prec = prec * 10 + (*fmt++ - '0');
            }
        }
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'z' || *fmt == 'j' || *fmt == 't') {
            if (*fmt == 'l' || *fmt == 'z' || *fmt == 'j' || *fmt == 't') {
                lng = 1;
            }
            fmt++;
        }
        switch (*fmt) {
        case 'd':
        case 'i': {
            int64_t v = lng ? va_arg(ap, long) : va_arg(ap, int);
            put_number(s, v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v, v < 0, 10, 0, width, prec, left, zero, sign);
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            uint64_t v = lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            unsigned base = *fmt == 'u' ? 10 : *fmt == 'o' ? 8 : 16;
            if (alt && base == 16 && v != 0) {
                put(s, '0');
                put(s, *fmt);
            }
            put_number(s, v, 0, base, *fmt == 'X', width, prec, left, zero, 0);
            break;
        }
        case 'p':
            put(s, '0');
            put(s, 'x');
            put_number(s, (uintptr_t)va_arg(ap, void *), 0, 16, 0, width, prec, left, zero, 0);
            break;
        case 'c': {
            char c = (char)va_arg(ap, int);
            if (!left) {
                pad(s, width - 1, ' ');
            }
            put(s, c);
            if (left) {
                pad(s, width - 1, ' ');
            }
            break;
        }
        case 's': {
            const char *str = va_arg(ap, const char *);
            if (str == NULL) {
                str = "(null)";
            }
            int n = (int)strnlen(str, prec >= 0 ? (size_t)prec : (size_t)-1);
            if (!left) {
                pad(s, width - n, ' ');
            }
            for (int i = 0; i < n; i++) {
                put(s, str[i]);
            }
            if (left) {
                pad(s, width - n, ' ');
            }
            break;
        }
        case 'f':
        case 'g':
        case 'e':
            put_double(s, va_arg(ap, double), width, prec, left);
            break;
        case '%':
            put(s, '%');
            break;
        case '\0':
            return total;
        default:
            put(s, '%');
            put(s, *fmt);
            break;
        }
    }
    return total;
}

int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
    struct sink s = { buf, n, 0, NULL };
    int r = vformat(&s, fmt, ap);
    if (n > 0) {
        buf[s.len < n ? s.len : n - 1] = '\0';
    }
    return r;
}

int vsprintf(char *buf, const char *fmt, va_list ap)
{
    return vsnprintf(buf, (size_t)1 << 30, fmt, ap);
}

int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char buf[512];
    struct sink s = { buf, sizeof buf, 0, f };
    int r = vformat(&s, fmt, ap);
    sink_flush(&s);
    return r;
}

int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }

#define VA_WRAP(call)    \
    va_list ap;          \
    va_start(ap, fmt);   \
    int r = call;        \
    va_end(ap);          \
    return r

int printf(const char *fmt, ...) { VA_WRAP(vfprintf(stdout, fmt, ap)); }
int fprintf(FILE *f, const char *fmt, ...) { VA_WRAP(vfprintf(f, fmt, ap)); }
int sprintf(char *buf, const char *fmt, ...) { VA_WRAP(vsprintf(buf, fmt, ap)); }
int snprintf(char *buf, size_t n, const char *fmt, ...) { VA_WRAP(vsnprintf(buf, n, fmt, ap)); }

/* ---- Scanning (integers, words, characters) ------------------------- */

int sscanf(const char *str, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const char *s = str;
    int count = 0;
    for (; *fmt != '\0'; fmt++) {
        if (isspace((unsigned char)*fmt)) {
            while (isspace((unsigned char)*s)) {
                s++;
            }
            continue;
        }
        if (*fmt != '%') {
            if (*s != *fmt) {
                break;
            }
            s++;
            continue;
        }
        fmt++;
        int width = 0;
        while (isdigit((unsigned char)*fmt)) {
            width = width * 10 + (*fmt++ - '0');
        }
        int lng = 0;
        while (*fmt == 'l' || *fmt == 'h') {
            lng = *fmt == 'l';
            fmt++;
        }
        char c = *fmt;
        if (c == 'n') {
            *va_arg(ap, int *) = (int)(s - str);
            continue;
        }
        if (c != 'c') {
            while (isspace((unsigned char)*s)) {
                s++;
            }
        }
        if (*s == '\0') {
            if (count == 0) {
                count = EOF;
            }
            break;
        }
        if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X' || c == 'o') {
            int base = c == 'x' || c == 'X' ? 16 : c == 'o' ? 8 : c == 'i' ? 0 : 10;
            char *end;
            long v = strtol(s, &end, base);
            if (end == s) {
                break;
            }
            s = end;
            if (lng) {
                *va_arg(ap, long *) = v;
            } else {
                *va_arg(ap, int *) = (int)v;
            }
            count++;
        } else if (c == 's') {
            char *out = va_arg(ap, char *);
            int n = 0;
            while (*s != '\0' && !isspace((unsigned char)*s) && (width == 0 || n < width)) {
                out[n++] = *s++;
            }
            out[n] = '\0';
            count++;
        } else if (c == 'c') {
            *va_arg(ap, char *) = *s++;
            count++;
        } else {
            break;
        }
    }
    va_end(ap);
    return count;
}

/* ---- Files ---------------------------------------------------------- */

FILE *fopen(const char *path, const char *mode)
{
    int flags;
    int plus = strchr(mode, '+') != NULL;
    if (mode[0] == 'r') {
        flags = plus ? HY_O_RDWR : HY_O_RDONLY;
    } else if (mode[0] == 'w') {
        flags = (plus ? HY_O_RDWR : HY_O_WRONLY) | HY_O_CREAT | HY_O_TRUNC;
    } else if (mode[0] == 'a') {
        flags = (plus ? HY_O_RDWR : HY_O_WRONLY) | HY_O_CREAT | HY_O_APPEND;
    } else {
        return NULL;
    }
    char abs_[256];
    long fd = hy_open(__hylibc_path(path, abs_, sizeof abs_), flags);
    if (fd < 0) {
        return NULL;
    }
    FILE *f = malloc(sizeof *f);
    if (f == NULL) {
        hy_close((int)fd);
        return NULL;
    }
    *f = (FILE){ (int)fd, 0, 0, -1 };
    return f;
}

int fclose(FILE *f)
{
    if (f == NULL) {
        return EOF;
    }
    long r = hy_close(f->fd);
    if (f < std_files || f >= std_files + 3) {
        free(f);
    }
    return r < 0 ? EOF : 0;
}

size_t fread(void *buf, size_t size, size_t n, FILE *f)
{
    size_t want = size * n, got = 0;
    if (want == 0) {
        return 0;
    }
    if (f->unget >= 0) {
        ((unsigned char *)buf)[got++] = (unsigned char)f->unget;
        f->unget = -1;
    }
    while (got < want) {
        long r = hy_read(f->fd, (char *)buf + got, want - got);
        if (r <= 0) {
            if (r < 0) {
                f->err = 1;
            } else {
                f->eof = 1;
            }
            break;
        }
        got += (size_t)r;
    }
    return got / size;
}

size_t fwrite(const void *buf, size_t size, size_t n, FILE *f)
{
    size_t want = size * n, done = 0;
    while (done < want) {
        long r = hy_write(f->fd, (const char *)buf + done, want - done);
        if (r <= 0) {
            f->err = 1;
            break;
        }
        done += (size_t)r;
    }
    return size == 0 ? 0 : done / size;
}

int fseek(FILE *f, long offset, int whence)
{
    f->unget = -1;
    f->eof = 0;
    return hy_seek(f->fd, offset, whence) < 0 ? -1 : 0;
}

long ftell(FILE *f)
{
    long pos = hy_seek(f->fd, 0, HY_SEEK_CUR);
    return pos < 0 ? -1 : pos - (f->unget >= 0);
}

int fflush(FILE *f) { (void)f; return 0; }
int feof(FILE *f) { return f->eof; }
int ferror(FILE *f) { return f->err; }
void setbuf(FILE *f, char *buf) { (void)f; (void)buf; }

int fgetc(FILE *f)
{
    unsigned char c;
    return fread(&c, 1, 1, f) == 1 ? c : EOF;
}

int getc(FILE *f) { return fgetc(f); }

char *fgets(char *s, int n, FILE *f)
{
    int i = 0;
    while (i < n - 1) {
        int c = fgetc(f);
        if (c == EOF) {
            break;
        }
        s[i++] = (char)c;
        if (c == '\n') {
            break;
        }
    }
    if (i == 0) {
        return NULL;
    }
    s[i] = '\0';
    return s;
}

int fputc(int c, FILE *f)
{
    char ch = (char)c;
    return fwrite(&ch, 1, 1, f) == 1 ? (unsigned char)c : EOF;
}

int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }

int fputs(const char *s, FILE *f)
{
    size_t n = strlen(s);
    return fwrite(s, 1, n, f) == n ? 0 : EOF;
}

int puts(const char *s)
{
    return fputs(s, stdout) == 0 && fputc('\n', stdout) != EOF ? 0 : EOF;
}

int remove(const char *path) { return unlink(path); }

int rename(const char *from, const char *to)
{
    /* No rename call yet: copy, then remove. */
    FILE *a = fopen(from, "rb");
    if (a == NULL) {
        return -1;
    }
    FILE *b = fopen(to, "wb");
    if (b == NULL) {
        fclose(a);
        return -1;
    }
    char buf[1024];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) {
        ok &= fwrite(buf, 1, n, b) == n;
    }
    fclose(a);
    fclose(b);
    return ok ? remove(from) : -1;
}
