/* hylibc: stdlib (numbers, sorting, exit) and the small POSIX subset. */
#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "hy.h"

int errno;

long strtol(const char *s, char **end, int base)
{
    const char *p = s;
    while (isspace((unsigned char)*p)) {
        p++;
    }
    int neg = 0;
    if (*p == '-' || *p == '+') {
        neg = *p == '-';
        p++;
    }
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] | 0x20) == 'x' && isxdigit((unsigned char)p[2])) {
        p += 2;
        base = 16;
    } else if (base == 0 && p[0] == '0') {
        base = 8;
    } else if (base == 0) {
        base = 10;
    }
    const char *start = p;
    unsigned long v = 0;
    for (;; p++) {
        int d;
        if (isdigit((unsigned char)*p)) {
            d = *p - '0';
        } else if (isalpha((unsigned char)*p)) {
            d = (*p | 0x20) - 'a' + 10;
        } else {
            break;
        }
        if (d >= base) {
            break;
        }
        v = v * (unsigned)base + (unsigned)d;
    }
    if (end != NULL) {
        *end = (char *)(p == start ? s : p);
    }
    return neg ? -(long)v : (long)v;
}

unsigned long strtoul(const char *s, char **end, int base) { return (unsigned long)strtol(s, end, base); }
int atoi(const char *s) { return (int)strtol(s, NULL, 10); }
long atol(const char *s) { return strtol(s, NULL, 10); }

double strtod(const char *s, char **end)
{
    const char *p = s;
    while (isspace((unsigned char)*p)) {
        p++;
    }
    double sign = 1.0, v = 0.0;
    if (*p == '-' || *p == '+') {
        sign = *p == '-' ? -1.0 : 1.0;
        p++;
    }
    const char *start = p;
    while (isdigit((unsigned char)*p)) {
        v = v * 10.0 + (*p++ - '0');
    }
    if (*p == '.') {
        double f = 0.1;
        for (p++; isdigit((unsigned char)*p); p++, f *= 0.1) {
            v += (*p - '0') * f;
        }
    }
    if (end != NULL) {
        *end = (char *)(p == start ? s : p);
    }
    return sign * v;
}

double atof(const char *s) { return strtod(s, NULL); }
int abs(int v) { return v < 0 ? -v : v; }
long labs(long v) { return v < 0 ? -v : v; }

static uint64_t seed = 1;
void srand(unsigned s) { seed = s; }
int rand(void)
{
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return (int)(seed >> 33);
}

/* Insertion sort for small runs, else a plain quicksort. */
static void swap_bytes(char *a, char *b, size_t n)
{
    while (n--) {
        char t = *a;
        *a++ = *b;
        *b++ = t;
    }
}

void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *))
{
    char *b = base;
    while (n > 8) {
        swap_bytes(b, b + (n / 2) * size, size);
        size_t last = 0;
        for (size_t i = 1; i < n; i++) {
            if (cmp(b + i * size, b) < 0) {
                swap_bytes(b + ++last * size, b + i * size, size);
            }
        }
        swap_bytes(b, b + last * size, size);
        qsort(b, last, size, cmp);
        b += (last + 1) * size;
        n -= last + 1;
    }
    for (size_t i = 1; i < n; i++) {
        for (size_t j = i; j > 0 && cmp(b + (j - 1) * size, b + j * size) > 0; j--) {
            swap_bytes(b + (j - 1) * size, b + j * size, size);
        }
    }
}

char *getenv(const char *name) { (void)name; return NULL; }
int system(const char *cmd) { (void)cmd; return -1; }

static void (*exit_fns[8])(void);
static int exit_count;

int atexit(void (*fn)(void))
{
    if (exit_count == 8) {
        return -1;
    }
    exit_fns[exit_count++] = fn;
    return 0;
}

_Noreturn void exit(int status)
{
    while (exit_count > 0) {
        exit_fns[--exit_count]();
    }
    hy_exit(status);
    for (;;) {
    }
}

_Noreturn void abort(void)
{
    hy_printf("abort()\n");
    exit(134);
}

void __hylibc_assert_fail(const char *expr, const char *file, int line)
{
    hy_printf("%s:%d: assertion failed: %s\n", file, line, expr);
    abort();
}

/* ---- POSIX subset --------------------------------------------------- */

static char cwd[256] = "/";

const char *__hylibc_path(const char *path, char *out, size_t size)
{
    if (path[0] == '/') {
        return path;
    }
    size_t n = strlen(cwd);
    if (n + 1 + strlen(path) + 1 > size) {
        return path; /* too long: the kernel will refuse it */
    }
    memcpy(out, cwd, n);
    if (n > 1) {
        out[n++] = '/';
    }
    strcpy(out + n, path);
    return out;
}

int chdir(const char *path)
{
    char buf[256];
    const char *p = __hylibc_path(path, buf, sizeof buf);
    struct hy_stat h;
    if (hy_stat(p, &h) < 0 || h.type != HY_TYPE_DIR || strlen(p) >= sizeof cwd) {
        errno = ENOTDIR;
        return -1;
    }
    strcpy(cwd, p);
    return 0;
}

char *getcwd(char *buf, size_t size)
{
    if (strlen(cwd) >= size) {
        errno = ERANGE;
        return NULL;
    }
    return strcpy(buf, cwd);
}

#define ABS(path) char abs_[256]; path = __hylibc_path(path, abs_, sizeof abs_)

static int ret(long r)
{
    if (r < 0) {
        errno = (int)-r;
        return -1;
    }
    return (int)r;
}

int open(const char *path, int flags, ...) { ABS(path); return ret(hy_open(path, flags)); }
int close(int fd) { return ret(hy_close(fd)); }
ssize_t read(int fd, void *buf, size_t n) { return ret(hy_read(fd, buf, n)); }
ssize_t write(int fd, const void *buf, size_t n) { return ret(hy_write(fd, buf, n)); }
off_t lseek(int fd, off_t off, int whence) { long r = hy_seek(fd, off, whence); return r < 0 ? ret(r) : r; }
int unlink(const char *path) { ABS(path); return ret(hy_unlink(path)); }
int rmdir(const char *path) { ABS(path); return ret(hy_unlink(path)); }
int mkdir(const char *path, mode_t mode) { ABS(path); (void)mode; return ret(hy_mkdir(path)); }

int stat(const char *path, struct stat *st)
{
    struct hy_stat h;
    ABS(path);
    if (ret(hy_stat(path, &h)) < 0) {
        return -1;
    }
    st->st_size = (off_t)h.size;
    st->st_mode = h.type == HY_TYPE_DIR ? S_IFDIR : S_IFREG;
    return 0;
}

int access(const char *path, int mode)
{
    struct hy_stat h;
    (void)mode;
    ABS(path);
    return ret(hy_stat(path, &h));
}

int usleep(unsigned usec) { hy_sleep_ms(usec / 1000); return 0; }
unsigned sleep(unsigned sec) { hy_sleep_ms((uint64_t)sec * 1000); return 0; }

int gettimeofday(struct timeval *tv, void *tz)
{
    (void)tz;
    uint64_t ms = hy_uptime_ms();
    tv->tv_sec = (time_t)(ms / 1000);
    tv->tv_usec = (long)(ms % 1000) * 1000;
    return 0;
}
