#include "lib/format.h"

#include <stdbool.h>
#include <stdint.h>

struct out {
    format_emit_fn emit;
    void *ctx;
    size_t count;
};

static void put(struct out *o, char c)
{
    o->emit(c, o->ctx);
    o->count++;
}

static void pad(struct out *o, char c, int n)
{
    while (n-- > 0) {
        put(o, c);
    }
}

/* Writes the digits of v in `base` into the end of buf, returns the start. */
static char *utoa(char *end, uint64_t v, unsigned base, bool upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char *p = end;

    do {
        *--p = digits[v % base];
        v /= base;
    } while (v != 0);
    return p;
}

static void put_field(struct out *o, const char *s, size_t len, int width,
                      bool left, char padc, bool negative)
{
    int fill = width - (int)len - (negative ? 1 : 0);

    if (negative && padc == '0') {
        put(o, '-');
    }
    if (!left) {
        pad(o, padc, fill);
    }
    if (negative && padc != '0') {
        put(o, '-');
    }
    for (size_t i = 0; i < len; i++) {
        put(o, s[i]);
    }
    if (left) {
        pad(o, ' ', fill);
    }
}

size_t format_v(format_emit_fn emit, void *ctx, const char *fmt, va_list ap)
{
    struct out o = { emit, ctx, 0 };

    while (*fmt != '\0') {
        if (*fmt != '%') {
            put(&o, *fmt++);
            continue;
        }

        const char *spec_start = fmt++;
        bool left = false;
        char padc = ' ';
        int width = 0;
        int length = 0; /* 0 = int, 1 = long, 2 = long long, 3 = size_t */

        for (;; fmt++) {
            if (*fmt == '-') {
                left = true;
            } else if (*fmt == '0') {
                padc = '0';
            } else {
                break;
            }
        }
        if (left) {
            padc = ' ';
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt++ - '0');
        }
        if (*fmt == 'l') {
            length = 1;
            if (*++fmt == 'l') {
                length = 2;
                fmt++;
            }
        } else if (*fmt == 'z') {
            length = 3;
            fmt++;
        }

        char buf[24];
        char *end = buf + sizeof buf;
        char *s;

        switch (*fmt) {
        case '%':
            put(&o, '%');
            break;
        case 'c': {
            char c = (char)va_arg(ap, int);
            put_field(&o, &c, 1, width, left, ' ', false);
            break;
        }
        case 's': {
            const char *str = va_arg(ap, const char *);
            size_t len = 0;
            if (str == NULL) {
                str = "(null)";
            }
            while (str[len] != '\0') {
                len++;
            }
            put_field(&o, str, len, width, left, ' ', false);
            break;
        }
        case 'd':
        case 'i': {
            int64_t v;
            if (length == 0) {
                v = va_arg(ap, int);
            } else if (length == 1) {
                v = va_arg(ap, long);
            } else if (length == 2) {
                v = va_arg(ap, long long);
            } else {
                v = (int64_t)va_arg(ap, size_t);
            }
            /* Negate in unsigned arithmetic: INT64_MIN has no positive twin. */
            uint64_t mag = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
            s = utoa(end, mag, 10, false);
            put_field(&o, s, (size_t)(end - s), width, left, padc, v < 0);
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            uint64_t v;
            if (length == 0) {
                v = va_arg(ap, unsigned int);
            } else if (length == 1) {
                v = va_arg(ap, unsigned long);
            } else if (length == 2) {
                v = va_arg(ap, unsigned long long);
            } else {
                v = va_arg(ap, size_t);
            }
            unsigned base = *fmt == 'u' ? 10 : 16;
            s = utoa(end, v, base, *fmt == 'X');
            put_field(&o, s, (size_t)(end - s), width, left, padc, false);
            break;
        }
        case 'p': {
            uint64_t v = (uint64_t)(uintptr_t)va_arg(ap, void *);
            s = utoa(end, v, 16, false);
            put(&o, '0');
            put(&o, 'x');
            pad(&o, '0', 16 - (int)(end - s));
            put_field(&o, s, (size_t)(end - s), 0, false, ' ', false);
            break;
        }
        default:
            /* Unknown or truncated conversion: show it as written. */
            for (const char *p = spec_start; p <= fmt && *p != '\0'; p++) {
                put(&o, *p);
            }
            if (*fmt == '\0') {
                return o.count;
            }
            break;
        }
        fmt++;
    }
    return o.count;
}

struct buf_ctx {
    char *buf;
    size_t size;
    size_t pos;
};

static void buf_emit(char c, void *ctx)
{
    struct buf_ctx *b = ctx;

    if (b->pos + 1 < b->size) {
        b->buf[b->pos] = c;
    }
    b->pos++;
}

size_t format_buf(char *buf, size_t size, const char *fmt, ...)
{
    struct buf_ctx b = { buf, size, 0 };
    va_list ap;

    va_start(ap, fmt);
    size_t n = format_v(buf_emit, &b, fmt, ap);
    va_end(ap);

    if (size > 0) {
        buf[b.pos < size ? b.pos : size - 1] = '\0';
    }
    return n;
}
