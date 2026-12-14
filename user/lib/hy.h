/* Minimal Hydrogen user runtime: system call wrappers and printing.
 * Project-owned; no host C library is involved (ADR 0008). */
#ifndef HYDROGEN_USER_HY_H
#define HYDROGEN_USER_HY_H

#include <stddef.h>
#include <stdint.h>

#include <hydrogen/syscall.h>

static inline long hy_syscall0(long n)
{
    long r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n) : "rcx", "r11", "memory");
    return r;
}

static inline long hy_syscall1(long n, long a)
{
    long r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a) : "rcx", "r11", "memory");
    return r;
}

static inline long hy_syscall3(long n, long a, long b, long c)
{
    long r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c)
                     : "rcx", "r11", "memory");
    return r;
}

__attribute__((noreturn)) void hy_exit(int status);
long hy_write(int fd, const void *buf, size_t len);
long hy_yield(void);
long hy_getpid(void);
long hy_sleep_ms(uint64_t ms);
long hy_abi_version(void);

long hy_open(const char *path, int flags);
long hy_read(int fd, void *buf, size_t len);
long hy_close(int fd);
long hy_readdir(int fd, struct hy_dirent *entry, size_t size);
long hy_stat(const char *path, struct hy_stat *st);
long hy_seek(int fd, int64_t offset, int whence);
long hy_mkdir(const char *path);
long hy_unlink(const char *path);
long hy_spawn(const char *path, const char *const *argv);
long hy_wait(long pid, int *status);
long hy_getppid(void);

/* Small helpers. */
int hy_streq(const char *a, const char *b);
void hy_puts(const char *s); /* to fd 1, no newline added */

/* printf to fd 1 (see kernel/src/lib/format.h for the supported subset). */
void hy_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
size_t hy_strlen(const char *s);

int main(int argc, char **argv);

#endif
