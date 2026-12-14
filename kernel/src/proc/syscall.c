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
#include "console/console.h"
#include "drivers/ac97.h"
#include "drivers/input.h"
#include "ipc/ipc.h"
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
/* Same, but sleep one timer tick instead of waiting for a wake-up. */
#define RESTART_SLEEP 0x7FFFFFFFFFFFFFFEll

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

static struct file *fd_any(uint64_t fd)
{
    if (fd >= PROC_MAX_FILES) {
        return NULL;
    }
    return sched_current()->process->files[fd];
}

/* A descriptor that refers to a file or directory. */
static struct file *fd_file(uint64_t fd)
{
    struct file *f = fd_any(fd);
    return f != NULL && f->kind == FILE_VNODE ? f : NULL;
}

static int install_fd(struct file *f)
{
    struct process *p = sched_current()->process;
    for (int fd = FIRST_FILE_FD; fd < PROC_MAX_FILES; fd++) {
        if (p->files[fd] == NULL) {
            p->files[fd] = f;
            return fd;
        }
    }
    return -HY_EMFILE;
}

static struct file *new_file(enum file_kind kind, void *obj)
{
    struct file *f = kzalloc(sizeof *f);
    if (f != NULL) {
        f->kind = kind;
        f->obj = obj;
        f->refs = 1;
        f->flags = HY_O_RDWR;
    }
    return f;
}

static struct chan_end *fd_chan(uint64_t fd)
{
    struct file *f = fd_any(fd);
    return f != NULL && f->kind == FILE_CHAN ? f->obj : NULL;
}

/* Byte-stream use of a channel by read() and write(): one message per
 * call, 256 bytes at most (ADR 0011). */
static int64_t chan_read_bytes(struct chan_end *e, uint64_t buf, uint64_t len)
{
    if (!user_range_ok(buf, len, true)) {
        return -HY_EFAULT;
    }
    struct chan_msg m;
    bool block;
    int n = chan_recv(e, &m, &block);
    if (block) {
        return RESTART_CALL;
    }
    if (m.file != NULL && n > 0) {
        file_release(m.file);
    }
    size_t copy = (size_t)n < len ? (size_t)n : len;
    memcpy((void *)(uintptr_t)buf, m.data, copy);
    return (int64_t)copy;
}

static int64_t chan_write_bytes(struct chan_end *e, uint64_t buf, uint64_t len)
{
    if (!user_range_ok(buf, len, false)) {
        return -HY_EFAULT;
    }
    uint64_t done = 0;
    while (done < len) {
        size_t n = len - done < CHAN_MSG_MAX ? len - done : CHAN_MSG_MAX;
        int r = chan_send(e, (const void *)(uintptr_t)(buf + done), n, NULL);
        if (r == -HY_EAGAIN) {
            return done > 0 ? (int64_t)done : RESTART_CALL;
        }
        if (r < 0) {
            return done > 0 ? (int64_t)done : r;
        }
        done += n;
    }
    return (int64_t)done;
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
    struct chan_end *ce = fd_chan(fd);
    if (ce != NULL) {
        return chan_read_bytes(ce, buf, len > CHAN_MSG_MAX ? CHAN_MSG_MAX : len);
    }
    if (fd == 0 && fd_any(0) == NULL) {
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
    struct file *f = fd_any(fd);
    if (f == NULL) {
        return fd <= 2 ? 0 : -HY_EBADF;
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

static int64_t sys_spawn(uint64_t upath, uint64_t uargv, uint64_t ufdmap)
{
    int32_t fdmap[3] = { -1, -1, -1 };
    if (ufdmap != 0) {
        if (!user_range_ok(ufdmap, sizeof fdmap, false)) {
            return -HY_EFAULT;
        }
        memcpy(fdmap, (const void *)(uintptr_t)ufdmap, sizeof fdmap);
        for (int i = 0; i < 3; i++) {
            if (fdmap[i] != -1 && fd_any((uint64_t)(int64_t)fdmap[i]) == NULL) {
                return -HY_EBADF;
            }
        }
    }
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
    if (r > 0) {
        /* The child is not running yet (interrupts are off): give it the
         * mapped descriptors as its 0, 1 and 2, or else the parent's own
         * 0, 1 and 2 (none means the console). */
        struct process *child = process_find(r);
        for (int i = 0; i < 3; i++) {
            struct file *f = fdmap[i] != -1 ? fd_any((uint64_t)(int64_t)fdmap[i]) : fd_any((uint64_t)i);
            if (f != NULL) {
                f->refs++;
                child->files[i] = f;
            }
        }
    }
    return r;
}

/* ---- Graphics, IPC and input (ADR 0011) ---------------------------- */

static int fb_owner;

void fb_release_owner(int pid)
{
    if (pid == 0 || fb_owner != pid) {
        return;
    }
    fb_owner = 0;
    input_set_owner(0);
    const struct fb_info *fb = fb_current();
    if (fb != NULL) {
        struct fb_info copy = *fb;
        fb_init(&copy); /* clears the screen */
        fb_console_set_enabled(true);
    }
    kprintf("[fb] screen returned to the text console\n");
}

static int64_t sys_fb_acquire(uint64_t uinfo)
{
    const struct fb_info *fb = fb_current();
    struct process *p = sched_current()->process;
    if (fb == NULL) {
        return -HY_ENOSYS;
    }
    if (!user_range_ok(uinfo, sizeof(struct hy_fb_info), true)) {
        return -HY_EFAULT;
    }
    if (fb_owner != 0) {
        return -HY_EBUSY;
    }
    uint64_t phys = virt_to_phys_hhdm((const void *)(uintptr_t)fb->base);
    uint64_t bytes = (uint64_t)fb->pitch * fb->height;
    for (uint64_t off = 0; off < bytes; off += PAGE_SIZE) {
        if (!vmm_map(p->space, USER_FB_BASE + off, phys + off,
                     PTE_USER | PTE_WRITE | PTE_NX | PTE_SHARED)) {
            return -HY_ENOMEM;
        }
    }
    fb_owner = p->pid;
    fb_console_set_enabled(false);
    input_set_owner(p->pid);
    struct hy_fb_info info = {
        .addr = USER_FB_BASE, .width = fb->width, .height = fb->height, .pitch = fb->pitch,
        .bpp = 32, .red_shift = fb->red_shift, .green_shift = fb->green_shift,
        .blue_shift = fb->blue_shift,
    };
    memcpy((void *)(uintptr_t)uinfo, &info, sizeof info);
    kprintf("[fb] pid %d owns the screen\n", p->pid);
    return 0;
}

static int64_t sys_shm_create(uint64_t pages)
{
    struct shm *s = shm_create(pages);
    if (s == NULL) {
        return pages == 0 || pages > SHM_MAX_PAGES ? -HY_EINVAL : -HY_ENOMEM;
    }
    struct file *f = new_file(FILE_SHM, s);
    if (f == NULL) {
        shm_put(s);
        return -HY_ENOMEM;
    }
    int fd = install_fd(f);
    if (fd < 0) {
        file_release(f);
    }
    return fd;
}

static int64_t sys_shm_map(uint64_t fd)
{
    struct file *f = fd_any(fd);
    if (f == NULL || f->kind != FILE_SHM) {
        return -HY_EBADF;
    }
    struct process *p = sched_current()->process;
    int slot = -1;
    for (int i = 0; i < PROC_MAX_MAPS && slot < 0; i++) {
        if (p->maps[i] == NULL) {
            slot = i;
        }
    }
    if (slot < 0) {
        return -HY_ENOMEM;
    }
    struct shm *s = f->obj;
    uint64_t base = p->mmap_next;
    for (size_t i = 0; i < s->pages; i++) {
        if (!vmm_map(p->space, base + i * PAGE_SIZE, s->frames[i],
                     PTE_USER | PTE_WRITE | PTE_NX | PTE_SHARED)) {
            return -HY_ENOMEM;
        }
    }
    shm_get(s);
    p->maps[slot] = s;
    p->map_base[slot] = base;
    p->mmap_next = base + (s->pages + 1) * PAGE_SIZE; /* one unmapped page between */
    return (int64_t)base;
}

static int64_t sys_audio_write(uint64_t buf, uint64_t len)
{
    if (!ac97_present()) {
        return -HY_ENODEV;
    }
    if (len == 0) {
        ac97_write(NULL, 0);
        return 0;
    }
    if (len > 65536) {
        len = 65536;
    }
    if (!user_range_ok(buf, len, false)) {
        return -HY_EFAULT;
    }
    size_t n = ac97_write((const void *)(uintptr_t)buf, (size_t)len);
    return n > 0 ? (int64_t)n : RESTART_SLEEP;
}

static int64_t sys_shm_unmap(uint64_t addr)
{
    struct process *p = sched_current()->process;
    for (int i = 0; i < PROC_MAX_MAPS; i++) {
        if (p->maps[i] != NULL && p->map_base[i] == addr) {
            struct shm *s = p->maps[i];
            for (size_t k = 0; k < s->pages; k++) {
                vmm_unmap(p->space, addr + k * PAGE_SIZE);
            }
            p->maps[i] = NULL;
            p->map_base[i] = 0;
            shm_put(s);
            return 0;
        }
    }
    return -HY_EINVAL;
}

static int64_t sys_chan_create(uint64_t ufds)
{
    if (!user_range_ok(ufds, 2 * sizeof(int32_t), true)) {
        return -HY_EFAULT;
    }
    struct chan_end *a, *b;
    if (!chan_create(&a, &b)) {
        return -HY_ENOMEM;
    }
    struct file *fa = new_file(FILE_CHAN, a);
    struct file *fb = new_file(FILE_CHAN, b);
    if (fa == NULL || fb == NULL) {
        if (fa != NULL) { file_release(fa); } else { chan_put(a); }
        if (fb != NULL) { file_release(fb); } else { chan_put(b); }
        return -HY_ENOMEM;
    }
    int da = install_fd(fa);
    int db = da >= 0 ? install_fd(fb) : -HY_EMFILE;
    if (db < 0) {
        if (da >= 0) {
            sched_current()->process->files[da] = NULL;
        }
        file_release(fa);
        file_release(fb);
        return -HY_EMFILE;
    }
    int32_t fds[2] = { da, db };
    memcpy((void *)(uintptr_t)ufds, fds, sizeof fds);
    return 0;
}

static int64_t sys_chan_send(uint64_t fd, uint64_t umsg, uint64_t flags)
{
    struct chan_end *e = fd_chan(fd);
    if (e == NULL) {
        return -HY_EBADF;
    }
    struct hy_msg m;
    if (!user_range_ok(umsg, sizeof m, false)) {
        return -HY_EFAULT;
    }
    memcpy(&m, (const void *)(uintptr_t)umsg, sizeof m);
    if (m.len > CHAN_MSG_MAX) {
        return -HY_EINVAL;
    }
    if (!user_range_ok((uint64_t)(uintptr_t)m.data, m.len, false)) {
        return -HY_EFAULT;
    }
    struct file *carried = NULL;
    if (m.fd != -1) {
        carried = fd_any((uint64_t)(int64_t)m.fd);
        if (carried == NULL) {
            return -HY_EBADF;
        }
        carried->refs++;
    }
    int r = chan_send(e, m.data, m.len, carried);
    if (r != 0 && carried != NULL) {
        carried->refs--;
    }
    if (r == -HY_EAGAIN) {
        if (flags & HY_NONBLOCK) {
            e->peer->writer = NULL;
            return -HY_EAGAIN;
        }
        return RESTART_CALL;
    }
    return r;
}

static int64_t sys_chan_recv(uint64_t fd, uint64_t umsg, uint64_t flags)
{
    struct chan_end *e = fd_chan(fd);
    if (e == NULL) {
        return -HY_EBADF;
    }
    struct hy_msg m;
    if (!user_range_ok(umsg, sizeof m, true)) {
        return -HY_EFAULT;
    }
    memcpy(&m, (const void *)(uintptr_t)umsg, sizeof m);
    if (!user_range_ok((uint64_t)(uintptr_t)m.data, m.len, true)) {
        return -HY_EFAULT;
    }
    if (e->count > 0 && e->queue[e->head].file != NULL) {
        /* Make sure the carried fd has a slot before taking the message. */
        struct process *p = sched_current()->process;
        bool free_slot = false;
        for (int i = FIRST_FILE_FD; i < PROC_MAX_FILES; i++) {
            free_slot = free_slot || p->files[i] == NULL;
        }
        if (!free_slot) {
            return -HY_EMFILE;
        }
    }
    if (e->count > 0 && e->queue[e->head].len > m.len) {
        return -HY_EINVAL; /* buffer too small; the message stays queued */
    }
    struct chan_msg msg;
    bool block;
    int n = chan_recv(e, &msg, &block);
    if (block) {
        return (flags & HY_NONBLOCK) ? -HY_EAGAIN : RESTART_CALL;
    }
    m.len = (uint32_t)n;
    m.fd = -1;
    if (n > 0) {
        memcpy(m.data, msg.data, (size_t)n);
        if (msg.file != NULL) {
            m.fd = install_fd(msg.file);
        }
    }
    memcpy((void *)(uintptr_t)umsg, &m, sizeof m);
    return n;
}

static int64_t sys_input_read(uint64_t ubuf, uint64_t max)
{
    if (input_owner() != sched_current()->process->pid) {
        return -HY_EPERM;
    }
    if (max > 64) {
        max = 64;
    }
    if (!user_range_ok(ubuf, max * sizeof(struct hy_input_event), true)) {
        return -HY_EFAULT;
    }
    struct hy_input_event ev[64];
    size_t n = input_pop(ev, max);
    memcpy((void *)(uintptr_t)ubuf, ev, n * sizeof ev[0]);
    return (int64_t)n;
}

static bool fd_readable(int32_t fd)
{
    if (fd == HY_POLL_INPUT) {
        return input_owner() == sched_current()->process->pid && input_pending() > 0;
    }
    struct file *f = fd_any((uint64_t)(int64_t)fd);
    if (f == NULL) {
        return false;
    }
    if (f->kind == FILE_CHAN) {
        return chan_readable(f->obj);
    }
    return true;
}

/* Returns how many entries are readable. Waits by re-checking every
 * timer tick until then or the timeout (ADR 0011). */
static int64_t sys_poll(uint64_t ufds, uint64_t count, int64_t timeout_ms)
{
    struct thread *t = sched_current();
    if (count > 16) {
        return -HY_EINVAL;
    }
    if (!user_range_ok(ufds, count * sizeof(struct hy_pollfd), true)) {
        return -HY_EFAULT;
    }
    struct hy_pollfd fds[16];
    memcpy(fds, (const void *)(uintptr_t)ufds, count * sizeof fds[0]);
    int64_t ready = 0;
    for (uint64_t i = 0; i < count; i++) {
        fds[i].revents = fd_readable(fds[i].fd) ? 1 : 0;
        ready += fds[i].revents;
    }
    uint64_t now = timer_ticks();
    if (ready == 0 && timeout_ms != 0) {
        if (t->poll_deadline == 0) {
            t->poll_deadline = timeout_ms < 0 ? UINT64_MAX
                                              : now + ((uint64_t)timeout_ms * TIMER_HZ + 999) / 1000;
        }
        if (now < t->poll_deadline) {
            return RESTART_SLEEP;
        }
    }
    t->poll_deadline = 0;
    memcpy((void *)(uintptr_t)ufds, fds, count * sizeof fds[0]);
    return ready;
}

static int64_t sys_service_register(uint64_t uname, uint64_t fd)
{
    char name[32];
    size_t n = 0;
    for (; n < sizeof name; n++) {
        if (!user_range_ok(uname + n, 1, false)) {
            return -HY_EFAULT;
        }
        name[n] = *(const char *)(uintptr_t)(uname + n);
        if (name[n] == '\0') {
            break;
        }
    }
    struct file *f = fd_any(fd);
    if (f == NULL || f->kind != FILE_CHAN) {
        return -HY_EBADF;
    }
    return n == sizeof name ? -HY_ENAMETOOLONG
                            : service_register(name, n, f, sched_current()->process->pid);
}

static int64_t sys_service_connect(uint64_t uname)
{
    char name[32];
    size_t n = 0;
    for (; n < sizeof name; n++) {
        if (!user_range_ok(uname + n, 1, false)) {
            return -HY_EFAULT;
        }
        name[n] = *(const char *)(uintptr_t)(uname + n);
        if (name[n] == '\0') {
            break;
        }
    }
    if (n == sizeof name) {
        return -HY_ENAMETOOLONG;
    }
    struct file *f;
    int r = service_connect(name, n, &f);
    if (r != 0) {
        return r;
    }
    int fd = install_fd(f);
    if (fd < 0) {
        file_release(f);
    }
    return fd;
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
    struct chan_end *ce = fd_chan(fd);
    if (ce != NULL) {
        return chan_write_bytes(ce, buf, len);
    }
    if (fd >= FIRST_FILE_FD || fd_any(fd) != NULL) {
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
        ret = sys_spawn(a0, a1, a2);
        break;
    case HY_SYS_WAIT:
        ret = sys_wait((int64_t)a0, a1);
        break;
    case HY_SYS_GETPPID:
        ret = t->process->ppid;
        break;
    case HY_SYS_FB_ACQUIRE:
        ret = sys_fb_acquire(a0);
        break;
    case HY_SYS_SHM_CREATE:
        ret = sys_shm_create(a0);
        break;
    case HY_SYS_SHM_MAP:
        ret = sys_shm_map(a0);
        break;
    case HY_SYS_CHAN_CREATE:
        ret = sys_chan_create(a0);
        break;
    case HY_SYS_CHAN_SEND:
        ret = sys_chan_send(a0, a1, a2);
        break;
    case HY_SYS_CHAN_RECV:
        ret = sys_chan_recv(a0, a1, a2);
        break;
    case HY_SYS_INPUT_READ:
        ret = sys_input_read(a0, a1);
        break;
    case HY_SYS_POLL:
        ret = sys_poll(a0, a1, (int64_t)a2);
        break;
    case HY_SYS_SERVICE_REGISTER:
        ret = sys_service_register(a0, a1);
        break;
    case HY_SYS_SERVICE_CONNECT:
        ret = sys_service_connect(a0);
        break;
    case HY_SYS_SHM_UNMAP:
        ret = sys_shm_unmap(a0);
        break;
    case HY_SYS_AUDIO_WRITE:
        ret = sys_audio_write(a0, a1);
        break;
    case HY_SYS_UPTIME_MS:
        ret = (int64_t)(timer_ticks() * (1000 / TIMER_HZ));
        break;
    default:
        ret = -HY_ENOSYS;
        break;
    }
    if (ret == RESTART_CALL || ret == RESTART_SLEEP) {
        /* Block (or sleep a tick), then execute the same syscall again. */
        f->rip -= 2;
        if (ret == RESTART_CALL) {
            t->state = THREAD_BLOCKED;
        } else {
            t->state = THREAD_SLEEPING;
            t->wake_tick = timer_ticks() + 1;
        }
        return sched_switch(f);
    }
    f->rax = (uint64_t)ret;
    return f;
}
