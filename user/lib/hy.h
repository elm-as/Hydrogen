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
/* fds: the child's 0, 1, 2 (-1 keeps the caller's own). */
long hy_spawn_fds(const char *path, const char *const *argv, const int32_t fds[3]);

/* H6: graphics, IPC and input (ADR 0011). */
long hy_fb_acquire(struct hy_fb_info *info);
long hy_shm_create(size_t pages);
void *hy_shm_map(int fd); /* NULL on error */
long hy_shm_unmap(void *addr);
long hy_chan_create(int32_t fds[2]);
long hy_chan_send(int fd, const void *data, uint32_t len, int pass_fd, int flags);
long hy_chan_recv(int fd, struct hy_msg *msg, int flags);
long hy_input_read(struct hy_input_event *ev, size_t max);
long hy_poll(struct hy_pollfd *fds, size_t count, long timeout_ms);
long hy_service_register(const char *name, int fd);
long hy_service_connect(const char *name);
uint64_t hy_uptime_ms(void);
long hy_audio_write(const void *samples, size_t len); /* ADR 0014 */

/* Small helpers. */
int hy_streq(const char *a, const char *b);
void hy_puts(const char *s); /* to fd 1, no newline added */

/* printf to fd 1 (see kernel/src/lib/format.h for the supported subset). */
void hy_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
size_t hy_strlen(const char *s);

int main(int argc, char **argv);

#endif
