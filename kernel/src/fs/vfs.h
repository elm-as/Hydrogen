#ifndef HYDROGEN_FS_VFS_H
#define HYDROGEN_FS_VFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <hydrogen/syscall.h>

/* Virtual file system (ADR 0009). A vnode is a reference to one file or
 * directory of one filesystem. Every vnode returned by a function below is
 * owned by the caller and released with vnode_put(). Two vnodes may refer
 * to the same file; filesystems keep their on-disk state up to date after
 * each call, so a fresh lookup always sees current data. */

struct vnode;
struct filesystem;

struct vnode_ops {
    /* Find `name` (len bytes) in directory `dir`. 0 or -HY_ENOENT... */
    int (*lookup)(struct vnode *dir, const char *name, size_t len, struct vnode **out);
    /* Bytes read, 0 at end of file, or a negative error. */
    int64_t (*read)(struct vnode *v, uint64_t off, void *buf, uint64_t len);
    /* Bytes written or a negative error. NULL for read-only filesystems. */
    int64_t (*write)(struct vnode *v, uint64_t off, const void *buf, uint64_t len);
    /* Next entry at or after *cookie: 1 with *out filled and *cookie moved
     * past it, 0 at the end, or a negative error. */
    int (*readdir)(struct vnode *dir, uint64_t *cookie, struct hy_dirent *out);
    int (*create)(struct vnode *dir, const char *name, size_t len, uint32_t type,
                  struct vnode **out);
    int (*unlink)(struct vnode *dir, const char *name, size_t len);
    int (*truncate)(struct vnode *v, uint64_t size);
};

struct filesystem {
    const char *name;
    const struct vnode_ops *ops;
    int (*root)(struct filesystem *fs, struct vnode **out);
    void *priv;
};

struct vnode {
    struct filesystem *fs;
    uint32_t type; /* HY_TYPE_FILE or HY_TYPE_DIR */
    uint32_t links;
    uint64_t size;
    uint64_t ino;
    union {
        struct {
            size_t index; /* SIZE_MAX for the root */
        } tar;
        struct {
            uint32_t first_cluster;
            uint32_t dir_cluster; /* first cluster of the parent directory */
            uint32_t entry_index; /* short entry index in the parent */
            bool is_root;
        } fat;
    } u;
};

struct vnode *vnode_new(struct filesystem *fs, uint32_t type);
void vnode_put(struct vnode *v);

/* Mount `fs` at the normalized absolute `path` ("/" first). */
int vfs_mount(const char *path, struct filesystem *fs);

/* Resolve a normalized absolute path. */
int vfs_lookup(const char *path, struct vnode **out);

/* Resolve the parent directory of a normalized path and point *name at
 * its last component. -HY_EINVAL for "/". */
int vfs_lookup_parent(const char *path, struct vnode **dir, const char **name, size_t *len);

/* Open file description, shared by fds (reference counted). Besides
 * files and directories it can hold the IPC objects of ADR 0011. */
enum file_kind {
    FILE_VNODE,
    FILE_SHM,  /* obj: struct shm */
    FILE_CHAN, /* obj: struct chan_end */
};

struct file {
    enum file_kind kind;
    void *obj;
    struct vnode *vnode;
    uint64_t offset;
    uint32_t flags;
    uint32_t refs;
};

void file_release(struct file *f);

/* Implemented by ipc/ipc.c (kernel) or by a stub (host tests). */
void ipc_object_release(enum file_kind kind, void *obj);

#endif
