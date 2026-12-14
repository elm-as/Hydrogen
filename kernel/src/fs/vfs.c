#include "fs/vfs.h"

#include "lib/string.h"
#include "mm/heap.h"

#define MAX_MOUNTS 4

struct mount {
    char path[HY_PATH_MAX + 1];
    size_t len;
    struct filesystem *fs;
};

static struct mount mounts[MAX_MOUNTS];
static size_t mount_count;

struct vnode *vnode_new(struct filesystem *fs, uint32_t type)
{
    struct vnode *v = kzalloc(sizeof *v);
    if (v != NULL) {
        v->fs = fs;
        v->type = type;
        v->links = 1;
    }
    return v;
}

void vnode_put(struct vnode *v)
{
    kfree(v);
}

int vfs_mount(const char *path, struct filesystem *fs)
{
    size_t len = strlen(path);
    if (mount_count == MAX_MOUNTS || len > HY_PATH_MAX) {
        return -HY_ENOMEM;
    }
    memcpy(mounts[mount_count].path, path, len + 1);
    mounts[mount_count].len = len;
    mounts[mount_count].fs = fs;
    mount_count++;
    return 0;
}

/* Longest mount whose path is `path` or a whole-component prefix of it. */
static const struct mount *find_mount(const char *path)
{
    const struct mount *best = NULL;
    for (size_t i = 0; i < mount_count; i++) {
        const struct mount *m = &mounts[i];
        bool match;
        if (m->len == 1) {
            match = true; /* "/" */
        } else {
            match = memcmp(path, m->path, m->len) == 0 &&
                    (path[m->len] == '\0' || path[m->len] == '/');
        }
        if (match && (best == NULL || m->len > best->len)) {
            best = m;
        }
    }
    return best;
}

int vfs_lookup(const char *path, struct vnode **out)
{
    const struct mount *m = find_mount(path);
    if (m == NULL) {
        return -HY_ENOENT;
    }
    struct vnode *cur;
    int r = m->fs->root(m->fs, &cur);
    if (r != 0) {
        return r;
    }
    const char *p = path + (m->len == 1 ? 0 : m->len);
    while (*p != '\0') {
        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *start = p;
        while (*p != '\0' && *p != '/') {
            p++;
        }
        if (cur->type != HY_TYPE_DIR) {
            vnode_put(cur);
            return -HY_ENOTDIR;
        }
        struct vnode *next;
        r = cur->fs->ops->lookup(cur, start, (size_t)(p - start), &next);
        vnode_put(cur);
        if (r != 0) {
            return r;
        }
        cur = next;
    }
    *out = cur;
    return 0;
}

int vfs_lookup_parent(const char *path, struct vnode **dir, const char **name, size_t *len)
{
    size_t n = strlen(path);
    size_t slash = n;
    while (slash > 0 && path[slash - 1] != '/') {
        slash--;
    }
    if (slash == n) {
        return -HY_EINVAL; /* "/" has no parent */
    }
    char parent[HY_PATH_MAX + 1];
    size_t plen = slash > 1 ? slash - 1 : 1;
    memcpy(parent, path, plen);
    parent[plen] = '\0';

    /* A mount point cannot be created or removed through its parent. */
    const struct mount *m = find_mount(path);
    if (m != NULL && m->len == n && m->len > 1) {
        return -HY_EPERM;
    }

    struct vnode *d;
    int r = vfs_lookup(parent, &d);
    if (r != 0) {
        return r;
    }
    if (d->type != HY_TYPE_DIR) {
        vnode_put(d);
        return -HY_ENOTDIR;
    }
    *dir = d;
    *name = path + slash;
    *len = n - slash;
    return 0;
}

void file_release(struct file *f)
{
    if (--f->refs == 0) {
        switch (f->kind) {
        case FILE_VNODE:
            vnode_put(f->vnode);
            break;
        case FILE_SHM:
        case FILE_CHAN:
            ipc_object_release(f->kind, f->obj);
            break;
        }
        kfree(f);
    }
}
