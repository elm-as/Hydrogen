#include "hy.h"

#include <stdarg.h>

#include "lib/format.h"

void hy_exit(int status)
{
    hy_syscall1(HY_SYS_EXIT, status);
    for (;;) {
        /* exit does not return; never fall through */
    }
}

long hy_write(int fd, const void *buf, size_t len)
{
    return hy_syscall3(HY_SYS_WRITE, fd, (long)buf, (long)len);
}

long hy_yield(void) { return hy_syscall0(HY_SYS_YIELD); }
long hy_getpid(void) { return hy_syscall0(HY_SYS_GETPID); }
long hy_sleep_ms(uint64_t ms) { return hy_syscall1(HY_SYS_SLEEP_MS, (long)ms); }
long hy_abi_version(void) { return hy_syscall0(HY_SYS_ABI_VERSION); }

long hy_open(const char *path, int flags) { return hy_syscall3(HY_SYS_OPEN, (long)path, flags, 0); }
long hy_read(int fd, void *buf, size_t len) { return hy_syscall3(HY_SYS_READ, fd, (long)buf, (long)len); }
long hy_close(int fd) { return hy_syscall1(HY_SYS_CLOSE, fd); }
long hy_readdir(int fd, struct hy_dirent *entry, size_t size)
{
    return hy_syscall3(HY_SYS_READDIR, fd, (long)entry, (long)size);
}
long hy_stat(const char *path, struct hy_stat *st)
{
    return hy_syscall3(HY_SYS_STAT, (long)path, (long)st, 0);
}
long hy_seek(int fd, int64_t offset, int whence) { return hy_syscall3(HY_SYS_SEEK, fd, offset, whence); }
long hy_mkdir(const char *path) { return hy_syscall1(HY_SYS_MKDIR, (long)path); }
long hy_unlink(const char *path) { return hy_syscall1(HY_SYS_UNLINK, (long)path); }

long hy_spawn(const char *path, const char *const *argv)
{
    return hy_syscall3(HY_SYS_SPAWN, (long)path, (long)argv, 0);
}
long hy_wait(long pid, int *status) { return hy_syscall3(HY_SYS_WAIT, pid, (long)status, 0); }
long hy_getppid(void) { return hy_syscall0(HY_SYS_GETPPID); }

int hy_streq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

void hy_puts(const char *s) { hy_write(1, s, hy_strlen(s)); }

size_t hy_strlen(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

/* Output is buffered per call so a line reaches the console in one write
 * and lines of concurrent processes do not mix mid-line. */
struct out {
    char buf[256];
    size_t len;
};

static void emit(char c, void *ctx)
{
    struct out *o = ctx;
    if (o->len == sizeof o->buf) {
        hy_write(1, o->buf, o->len);
        o->len = 0;
    }
    o->buf[o->len++] = c;
}

void hy_printf(const char *fmt, ...)
{
    struct out o = { .len = 0 };
    va_list ap;

    va_start(ap, fmt);
    format_v(emit, &o, fmt, ap);
    va_end(ap);
    if (o.len > 0) {
        hy_write(1, o.buf, o.len);
    }
}

long hy_spawn_fds(const char *path, const char *const *argv, const int32_t fds[3])
{
    return hy_syscall3(HY_SYS_SPAWN, (long)path, (long)argv, (long)fds);
}

long hy_fb_acquire(struct hy_fb_info *info)
{
    return hy_syscall1(HY_SYS_FB_ACQUIRE, (long)info);
}

long hy_shm_create(size_t pages)
{
    return hy_syscall1(HY_SYS_SHM_CREATE, (long)pages);
}

void *hy_shm_map(int fd)
{
    long r = hy_syscall1(HY_SYS_SHM_MAP, fd);
    return r < 0 ? NULL : (void *)r;
}

long hy_chan_create(int32_t fds[2])
{
    return hy_syscall1(HY_SYS_CHAN_CREATE, (long)fds);
}

long hy_chan_send(int fd, const void *data, uint32_t len, int pass_fd, int flags)
{
    struct hy_msg m = { .data = (void *)(uintptr_t)data, .len = len, .fd = pass_fd };
    return hy_syscall3(HY_SYS_CHAN_SEND, fd, (long)&m, flags);
}

long hy_chan_recv(int fd, struct hy_msg *msg, int flags)
{
    return hy_syscall3(HY_SYS_CHAN_RECV, fd, (long)msg, flags);
}

long hy_input_read(struct hy_input_event *ev, size_t max)
{
    return hy_syscall3(HY_SYS_INPUT_READ, (long)ev, (long)max, 0);
}

long hy_poll(struct hy_pollfd *fds, size_t count, long timeout_ms)
{
    return hy_syscall3(HY_SYS_POLL, (long)fds, (long)count, timeout_ms);
}

long hy_service_register(const char *name, int fd)
{
    return hy_syscall3(HY_SYS_SERVICE_REGISTER, (long)name, fd, 0);
}

long hy_service_connect(const char *name)
{
    return hy_syscall1(HY_SYS_SERVICE_CONNECT, (long)name);
}

long hy_audio_write(const void *samples, size_t len)
{
    return hy_syscall3(HY_SYS_AUDIO_WRITE, (long)samples, (long)len, 0);
}

uint64_t hy_uptime_ms(void)
{
    return (uint64_t)hy_syscall0(HY_SYS_UPTIME_MS);
}

long hy_shm_unmap(void *addr)
{
    return hy_syscall1(HY_SYS_SHM_UNMAP, (long)addr);
}
