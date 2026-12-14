/* System call dispatch (ADR 0008). Runs with interrupts disabled (SFMASK
 * clears IF), on the calling thread's kernel stack. */

#include <stdbool.h>
#include <stdint.h>

#include "arch/x86_64/apic.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/serial.h"
#include "console/fb.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/proc.h"
#include "proc/syscall.h"
#include "console/tty.h"
#include "fs/path.h"
#include "fs/vfs.h"
#include "lib/string.h"
#include "mm/heap.h"

#include <hydrogen/syscall.h>

#define WRITE_MAX (64 * 1024)
#define IO_MAX (1024 * 1024)
#define FIRST_FILE_FD 3
#define SPAWN_IMAGE_MAX (16u * 1024 * 1024)

/* Internal result: the call cannot finish now. The thread blocks and the
 * call runs again from the start when the thread is woken (ADR 0010). */
#define RESTART_CALL 0x7FFFFFFFFFFFFFFFll

bool user_range_ok(uint64_t addr, uint64_t len, bool writable)
{
    if (len == 0) {
        return true;
    }
    uint64_t end = addr + len;
    if (end < addr || end > USER_SPACE_TOP) {
        return false;
    }
    address_space_t as = sched_current()->process->space;
    for (uint64_t page = addr & ~(PAGE_SIZE - 1); page < end; page += PAGE_SIZE) {
        uint64_t flags = 0;
        if (vmm_translate(as, page, &flags) == 0 || !(flags & PTE_USER) ||
            (writable && !(flags & PTE_WRITE))) {
            return false;
        }
    }
    return true;
}

/* ---- Files (ADR 0009) ---------------------------------------------- */

/* Copy a NUL-terminated user path and normalize it. */
static int user_path(uint64_t addr, char *out)
{
    char raw[HY_PATH_MAX + 1];
    for (size_t i = 0; i < sizeof raw; i++) {
        if ((i == 0 || ((addr + i) & (PAGE_SIZE - 1)) == 0) && !user_range_ok(addr + i, 1, false)) {
            return -HY_EFAULT;
        }
        raw[i] = *(const char *)(uintptr_t)(addr + i);
        if (raw[i] == '\0') {
            return path_normalize(raw, out, HY_PATH_MAX + 1);
        }
    }
    return -HY_ENAMETOOLONG;
}

static struct file *fd_file(uint64_t fd)
{
    if (fd < FIRST_FILE_FD || fd >= PROC_MAX_FILES) {
        return NULL;
    }
    return sched_current()->process->files[fd];
}

static bool fs_writable(struct vnode *v)
{
    return v->fs->ops->write != NULL;
}

static int64_t sys_open(uint64_t upath, uint64_t flags)
{
    char path[HY_PATH_MAX + 1];
    int r = user_path(upath, path);
    if (r != 0) {
        return r;
    }
    uint32_t acc = flags & HY_O_ACCMODE;
    if (acc == HY_O_ACCMODE || (flags & ~(uint64_t)(HY_O_ACCMODE | HY_O_CREAT | HY_O_TRUNC | HY_O_APPEND))) {
        return -HY_EINVAL;
    }
    bool writing = acc != HY_O_RDONLY;

    struct vnode *v;
    r = vfs_lookup(path, &v);
    if (r == -HY_ENOENT && (flags & HY_O_CREAT)) {
        struct vnode *dir;
        const char *name;
        size_t len;
        if ((r = vfs_lookup_parent(path, &dir, &name, &len)) != 0) {
            return r;
        }
        r = dir->fs->ops->create(dir, name, len, HY_TYPE_FILE, &v);
        vnode_put(dir);
    }
    if (r != 0) {
        return r;
    }
    if (writing && v->type == HY_TYPE_DIR) {
        r = -HY_EISDIR;
    } else if (writing && !fs_writable(v)) {
        r = -HY_EROFS;
    } else if (writing && (flags & HY_O_TRUNC) && v->size != 0) {
        r = v->fs->ops->truncate(v, 0);
    }
    if (r != 0) {
        vnode_put(v);
        return r;
    }

    struct process *p = sched_current()->process;
    for (int fd = FIRST_FILE_FD; fd < PROC_MAX_FILES; fd++) {
        if (p->files[fd] == NULL) {
            struct file *f = kzalloc(sizeof *f);
            if (f == NULL) {
                vnode_put(v);
                return -HY_ENOMEM;
            }
            f->vnode = v;
            f->flags = (uint32_t)flags;
            f->refs = 1;
            p->files[fd] = f;
            return fd;
        }
    }
    vnode_put(v);
    return -HY_EMFILE;
}

static int64_t sys_read(uint64_t fd, uint64_t buf, uint64_t len)
{
    if (fd == 0) {
        if (!user_range_ok(buf, len, true)) {
            return -HY_EFAULT;
        }
        char line[256];
        bool block;
        int64_t n = tty_read(line, len < sizeof line ? len : sizeof line, &block);
        if (block) {
            return RESTART_CALL;
        }
        memcpy((void *)(uintptr_t)buf, line, (size_t)n);
        return n;
    }
    struct file *f = fd_file(fd);
    if (f == NULL || (f->flags & HY_O_ACCMODE) == HY_O_WRONLY) {
        return -HY_EBADF;
    }
    if (f->vnode->type == HY_TYPE_DIR) {
        return -HY_EISDIR;
    }
    if (len > IO_MAX) {
        len = IO_MAX;
    }
    if (!user_range_ok(buf, len, true)) {
        return -HY_EFAULT;
    }
    int64_t r = f->vnode->fs->ops->read(f->vnode, f->offset, (void *)(uintptr_t)buf, len);
    if (r > 0) {
        f->offset += (uint64_t)r;
    }
    return r;
}

static int64_t file_write(struct file *f, uint64_t buf, uint64_t len)
{
    if ((f->flags & HY_O_ACCMODE) == HY_O_RDONLY) {
        return -HY_EBADF;
    }
    if (len > IO_MAX) {
        len = IO_MAX;
    }
    if (!user_range_ok(buf, len, false)) {
        return -HY_EFAULT;
    }
    if (f->flags & HY_O_APPEND) {
        f->offset = f->vnode->size;
    }
    int64_t r = f->vnode->fs->ops->write(f->vnode, f->offset, (const void *)(uintptr_t)buf, len);
    if (r > 0) {
        f->offset += (uint64_t)r;
    }
    return r;
}

static int64_t sys_close(uint64_t fd)
{
    if (fd < FIRST_FILE_FD) {
        return fd <= 2 ? 0 : -HY_EBADF;
    }
    struct file *f = fd_file(fd);
    if (f == NULL) {
        return -HY_EBADF;
    }
    sched_current()->process->files[fd] = NULL;
    file_release(f);
    return 0;
}

static int64_t sys_readdir(uint64_t fd, uint64_t uentry, uint64_t size)
{
    struct file *f = fd_file(fd);
    if (f == NULL) {
        return -HY_EBADF;
    }
    if (f->vnode->type != HY_TYPE_DIR) {
        return -HY_ENOTDIR;
    }
    if (size < sizeof(struct hy_dirent)) {
        return -HY_EINVAL;
    }
    if (!user_range_ok(uentry, sizeof(struct hy_dirent), true)) {
        return -HY_EFAULT;
    }
    struct hy_dirent d;
    int r = f->vnode->fs->ops->readdir(f->vnode, &f->offset, &d);
    if (r == 1) {
        memcpy((void *)(uintptr_t)uentry, &d, sizeof d);
    }
    return r;
}

static int64_t sys_stat(uint64_t upath, uint64_t ust)
{
    char path[HY_PATH_MAX + 1];
    int r = user_path(upath, path);
    if (r != 0) {
        return r;
    }
    if (!user_range_ok(ust, sizeof(struct hy_stat), true)) {
        return -HY_EFAULT;
    }
    struct vnode *v;
    if ((r = vfs_lookup(path, &v)) != 0) {
        return r;
    }
    struct hy_stat st = { .inode = v->ino, .size = v->size, .type = v->type, .links = v->links };
    vnode_put(v);
    memcpy((void *)(uintptr_t)ust, &st, sizeof st);
    return 0;
}

static int64_t sys_seek(uint64_t fd, int64_t off, uint64_t whence)
{
    struct file *f = fd_file(fd);
    if (f == NULL) {
        return -HY_EBADF;
    }
    if (f->vnode->type == HY_TYPE_DIR) {
        return -HY_EISDIR;
    }
    int64_t base;
    switch (whence) {
    case HY_SEEK_SET: base = 0; break;
    case HY_SEEK_CUR: base = (int64_t)f->offset; break;
    case HY_SEEK_END: base = (int64_t)f->vnode->size; break;
    default: return -HY_EINVAL;
    }
    int64_t pos = base + off;
    if ((off < 0 && pos > base) || pos < 0) {
        return -HY_EINVAL;
    }
    f->offset = (uint64_t)pos;
    return pos;
}

static int64_t sys_mkdir(uint64_t upath)
{
    char path[HY_PATH_MAX + 1];
    int r = user_path(upath, path);
    if (r != 0) {
        return r;
    }
    struct vnode *v, *dir;
    if (vfs_lookup(path, &v) == 0) {
        vnode_put(v);
        return -HY_EEXIST;
    }
    const char *name;
    size_t len;
    if ((r = vfs_lookup_parent(path, &dir, &name, &len)) != 0) {
        return r;
    }
    r = dir->fs->ops->create(dir, name, len, HY_TYPE_DIR, &v);
    vnode_put(dir);
    if (r == 0) {
        vnode_put(v);
    }
    return r;
}

static int64_t sys_unlink(uint64_t upath)
{
    char path[HY_PATH_MAX + 1];
    int r = user_path(upath, path);
    if (r != 0) {
        return r;
    }
    struct vnode *dir;
    const char *name;
    size_t len;
    if ((r = vfs_lookup_parent(path, &dir, &name, &len)) != 0) {
        return r;
    }
    r = dir->fs->ops->unlink(dir, name, len);
    vnode_put(dir);
    return r;
}

/* ---- Programs (ADR 0010) ------------------------------------------- */

static int64_t sys_spawn(uint64_t upath, uint64_t uargv)
{
    char path[HY_PATH_MAX + 1];
    int r = user_path(upath, path);
    if (r != 0) {
        return r;
    }
    /* Arguments: copied into one kernel buffer before anything else. */
    char *text = kmalloc(PROC_ARGS_BYTES);
    const char *argv[PROC_MAX_ARGS];
    size_t argc = 0, used = 0;
    if (text == NULL) {
        return -HY_ENOMEM;
    }
    for (;; argc++) {
        uint64_t slot = uargv + argc * 8;
        if (uargv == 0) {
            break;
        }
        if (!user_range_ok(slot, 8, false)) {
            kfree(text);
            return -HY_EFAULT;
        }
        uint64_t s = *(const uint64_t *)(uintptr_t)slot;
        if (s == 0) {
            break;
        }
        if (argc == PROC_MAX_ARGS) {
            kfree(text);
            return -HY_EINVAL;
        }
        argv[argc] = text + used;
        for (;;) {
            if (used == PROC_ARGS_BYTES) {
                kfree(text);
                return -HY_EINVAL;
            }
            if (!user_range_ok(s, 1, false)) {
                kfree(text);
                return -HY_EFAULT;
            }
            char c = *(const char *)(uintptr_t)s++;
            text[used++] = c;
            if (c == '\0') {
                break;
            }
        }
    }

    struct vnode *v;
    if ((r = vfs_lookup(path, &v)) != 0) {
        kfree(text);
        return r;
    }
    if (v->type != HY_TYPE_FILE || v->size > SPAWN_IMAGE_MAX) {
        r = v->type != HY_TYPE_FILE ? -HY_EISDIR : -HY_ENOMEM;
        vnode_put(v);
        kfree(text);
        return r;
    }
    uint8_t *image = kmalloc(v->size + 1);
    int64_t got = image != NULL ? v->fs->ops->read(v, 0, image, v->size) : -HY_ENOMEM;
    size_t size = v->size;
    vnode_put(v);
    if (got != (int64_t)size) {
        kfree(image);
        kfree(text);
        return got < 0 ? got : -HY_EIO;
    }
    size_t name_len;
    size_t name_at = path_split_last(path, &name_len);
    const char *why;
    r = process_spawn(path + name_at, image, size, argv, argc, sched_current()->process->pid, &why);
    kfree(image);
    kfree(text);
    return r;
}

static int64_t sys_wait(int64_t pid, uint64_t ustatus)
{
    if (ustatus != 0 && !user_range_ok(ustatus, sizeof(int32_t), true)) {
        return -HY_EFAULT;
    }
    int status = 0;
    bool block;
    int r = process_wait((int)pid, &status, &block);
    if (block) {
        return RESTART_CALL;
    }
    if (r > 0 && ustatus != 0) {
        *(int32_t *)(uintptr_t)ustatus = status;
    }
    return r;
}

static int64_t sys_write(uint64_t fd, uint64_t buf, uint64_t len)
{
    if (fd >= FIRST_FILE_FD) {
        struct file *f = fd_file(fd);
        return f != NULL ? file_write(f, buf, len) : -HY_EBADF;
    }
    if (fd != 1 && fd != 2) {
        return -HY_EBADF;
    }
    if (len > WRITE_MAX) {
        len = WRITE_MAX;
    }
    if (!user_range_ok(buf, len, false)) {
        return -HY_EFAULT;
    }
    const char *p = (const char *)(uintptr_t)buf;
    for (uint64_t i = 0; i < len; i++) {
        serial_putc(p[i]);
        fb_console_putc(p[i]);
    }
    return (int64_t)len;
}

struct interrupt_frame *syscall_dispatch(struct interrupt_frame *f)
{
    struct thread *t = sched_current();
    uint64_t a0 = f->rdi, a1 = f->rsi, a2 = f->rdx;
    int64_t ret;

    switch (f->rax) {
    case HY_SYS_ABI_VERSION:
        ret = HY_ABI_VERSION;
        break;
    case HY_SYS_EXIT:
        return process_exit_current(f, (int)a0);
    case HY_SYS_WRITE:
        ret = sys_write(a0, a1, a2);
        break;
    case HY_SYS_YIELD:
        f->rax = 0;
        return sched_switch(f);
    case HY_SYS_GETPID:
        ret = t->process->pid;
        break;
    case HY_SYS_SLEEP_MS:
        f->rax = 0;
        t->wake_tick = timer_ticks() + (a0 * TIMER_HZ + 999) / 1000;
        t->state = THREAD_SLEEPING;
        return sched_switch(f);
    case HY_SYS_OPEN:
        ret = sys_open(a0, a1);
        break;
    case HY_SYS_READ:
        ret = sys_read(a0, a1, a2);
        break;
    case HY_SYS_CLOSE:
        ret = sys_close(a0);
        break;
    case HY_SYS_READDIR:
        ret = sys_readdir(a0, a1, a2);
        break;
    case HY_SYS_STAT:
        ret = sys_stat(a0, a1);
        break;
    case HY_SYS_SEEK:
        ret = sys_seek(a0, (int64_t)a1, a2);
        break;
    case HY_SYS_MKDIR:
        ret = sys_mkdir(a0);
        break;
    case HY_SYS_UNLINK:
        ret = sys_unlink(a0);
        break;
    case HY_SYS_SPAWN:
        ret = sys_spawn(a0, a1);
        break;
    case HY_SYS_WAIT:
        ret = sys_wait((int64_t)a0, a1);
        break;
    case HY_SYS_GETPPID:
        ret = t->process->ppid;
        break;
    default:
        ret = -HY_ENOSYS;
        break;
    }
    if (ret == RESTART_CALL) {
        /* Block, then execute the same syscall instruction again. */
        f->rip -= 2;
        t->state = THREAD_BLOCKED;
        return sched_switch(f);
    }
    f->rax = (uint64_t)ret;
    return f;
}
