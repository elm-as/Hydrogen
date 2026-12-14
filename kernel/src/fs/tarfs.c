/* The initramfs as a read-only filesystem. Every entry of the archive is
 * a file or a directory; lookups compare full paths. */

#include "fs/tar.h"
#include "fs/vfs.h"
#include "lib/string.h"
#include "mm/heap.h"

struct tarfs {
    struct filesystem fs;
    struct tar_entry *entries;
    size_t count;
};

static struct tarfs *of(struct vnode *v)
{
    return v->fs->priv;
}

/* Path of a directory vnode ("" for the root, so children are "/name"). */
static const char *dir_path(struct vnode *dir, size_t *len)
{
    if (dir->u.tar.index == SIZE_MAX) {
        *len = 0;
        return "";
    }
    const char *p = of(dir)->entries[dir->u.tar.index].path;
    *len = strlen(p);
    return p;
}

static struct vnode *make(struct tarfs *t, size_t index)
{
    struct tar_entry *e = &t->entries[index];
    struct vnode *v = vnode_new(&t->fs, e->type);
    if (v != NULL) {
        v->size = e->size;
        v->ino = index + 2;
        v->u.tar.index = index;
    }
    return v;
}

static int t_root(struct filesystem *fs, struct vnode **out)
{
    struct vnode *v = vnode_new(fs, HY_TYPE_DIR);
    if (v == NULL) {
        return -HY_ENOMEM;
    }
    v->ino = 1;
    v->u.tar.index = SIZE_MAX;
    *out = v;
    return 0;
}

static int t_lookup(struct vnode *dir, const char *name, size_t len, struct vnode **out)
{
    struct tarfs *t = of(dir);
    size_t dlen;
    const char *d = dir_path(dir, &dlen);
    for (size_t i = 0; i < t->count; i++) {
        const char *p = t->entries[i].path;
        if (memcmp(p, d, dlen) == 0 && p[dlen] == '/' && memcmp(p + dlen + 1, name, len) == 0 &&
            p[dlen + 1 + len] == '\0') {
            *out = make(t, i);
            return *out != NULL ? 0 : -HY_ENOMEM;
        }
    }
    return -HY_ENOENT;
}

static int64_t t_read(struct vnode *v, uint64_t off, void *buf, uint64_t len)
{
    if (v->type != HY_TYPE_FILE) {
        return -HY_EISDIR;
    }
    if (off >= v->size) {
        return 0;
    }
    if (len > v->size - off) {
        len = v->size - off;
    }
    memcpy(buf, of(v)->entries[v->u.tar.index].data + off, len);
    return (int64_t)len;
}

static int t_readdir(struct vnode *dir, uint64_t *cookie, struct hy_dirent *out)
{
    struct tarfs *t = of(dir);
    size_t dlen;
    const char *d = dir_path(dir, &dlen);
    for (size_t i = *cookie; i < t->count; i++) {
        const char *p = t->entries[i].path;
        if (memcmp(p, d, dlen) != 0 || p[dlen] != '/') {
            continue;
        }
        const char *name = p + dlen + 1;
        size_t n = strlen(name);
        bool direct = true;
        for (size_t k = 0; k < n; k++) {
            if (name[k] == '/') {
                direct = false;
            }
        }
        if (!direct) {
            continue;
        }
        memset(out, 0, sizeof *out);
        out->inode = i + 2;
        out->type = t->entries[i].type;
        memcpy(out->name, name, n < sizeof out->name ? n : sizeof out->name - 1);
        *cookie = i + 1;
        return 1;
    }
    *cookie = t->count;
    return 0;
}

static int t_create(struct vnode *dir, const char *name, size_t len, uint32_t type,
                    struct vnode **out)
{
    (void)dir, (void)name, (void)len, (void)type, (void)out;
    return -HY_EROFS;
}

static int t_unlink(struct vnode *dir, const char *name, size_t len)
{
    (void)dir, (void)name, (void)len;
    return -HY_EROFS;
}

static int t_truncate(struct vnode *v, uint64_t size)
{
    (void)v, (void)size;
    return -HY_EROFS;
}

static const struct vnode_ops tar_ops = {
    .lookup = t_lookup,
    .read = t_read,
    .write = NULL,
    .readdir = t_readdir,
    .create = t_create,
    .unlink = t_unlink,
    .truncate = t_truncate,
};

const char *tarfs_create(const void *data, size_t size, struct filesystem **out)
{
    size_t count;
    const char *why = tar_parse(data, size, NULL, 0, &count);
    if (why != NULL) {
        return why;
    }
    struct tarfs *t = kzalloc(sizeof *t);
    struct tar_entry *entries = kmalloc(count * sizeof *entries + 1);
    if (t == NULL || entries == NULL) {
        kfree(t);
        kfree(entries);
        return "out of memory";
    }
    why = tar_parse(data, size, entries, count, &count);
    if (why != NULL) {
        kfree(t);
        kfree(entries);
        return why;
    }
    t->entries = entries;
    t->count = count;
    t->fs = (struct filesystem){ .name = "initramfs", .ops = &tar_ops, .root = t_root, .priv = t };
    *out = &t->fs;
    return NULL;
}
