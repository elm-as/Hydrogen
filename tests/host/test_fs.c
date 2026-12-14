/* Host tests for the filesystem code (ADR 0009): path normalization, the
 * ustar parser and the FAT32 driver. The FAT32 driver is the kernel's own
 * source, run against disk images held in memory:
 *   test_fs <image made by mkfat32> <image made by mkfs.fat> <tar archive>
 * Both images are written back after the test so the Makefile can check
 * them with fsck.fat, an independent implementation. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs/fat32.h"
#include "fs/path.h"
#include "fs/tar.h"
#include "fs/vfs.h"

long shim_live_allocations;
static int checks, failures;

#define CHECK(cond, ...)                                    \
    do {                                                    \
        checks++;                                           \
        if (!(cond)) {                                      \
            failures++;                                     \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);     \
            printf(__VA_ARGS__);                            \
            printf("\n");                                   \
        }                                                   \
    } while (0)

/* ---- paths ---------------------------------------------------------- */

static void path_case(const char *in, int want_r, const char *want)
{
    char out[HY_PATH_MAX + 1];
    int r = path_normalize(in, out, sizeof out);
    CHECK(r == want_r && (r != 0 || strcmp(out, want) == 0), "normalize(%s) = %d '%s', want %d '%s'",
          in, r, r == 0 ? out : "", want_r, want ? want : "");
}

static void test_paths(void)
{
    path_case("/", 0, "/");
    path_case("//", 0, "/");
    path_case("/a/b/c", 0, "/a/b/c");
    path_case("/a//b///c/", 0, "/a/b/c");
    path_case("/a/./b/.", 0, "/a/b");
    path_case("/a/b/../c", 0, "/a/c");
    path_case("/../..", 0, "/");
    path_case("/a/..", 0, "/");
    path_case("/a/../../b", 0, "/b");
    path_case("/..a/.b", 0, "/..a/.b");
    path_case("relative", -HY_EINVAL, NULL);
    path_case("", -HY_EINVAL, NULL);

    char long_name[80];
    memset(long_name, 'x', sizeof long_name);
    long_name[0] = '/';
    long_name[61] = '\0'; /* 60-byte component */
    path_case(long_name, -HY_ENAMETOOLONG, NULL);
    long_name[60] = '\0'; /* 59 bytes: the maximum */
    path_case(long_name, 0, long_name);

    char deep[400];
    size_t n = 0;
    while (n + 10 < sizeof deep) {
        memcpy(deep + n, "/abcdefghi", 10);
        n += 10;
    }
    deep[n] = '\0';
    path_case(deep, -HY_ENAMETOOLONG, NULL);

    size_t name_len;
    CHECK(path_split_last("/a/bc", &name_len) == 3 && name_len == 2, "split /a/bc");
    CHECK(path_split_last("/", &name_len) == 1 && name_len == 0, "split /");
}

/* ---- tar ------------------------------------------------------------ */

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n);
    if (buf != NULL && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static void test_tar(const char *archive)
{
    size_t size;
    uint8_t *tar = read_file(archive, &size);
    CHECK(tar != NULL, "cannot read %s", archive);
    if (tar == NULL) {
        return;
    }
    size_t count = 0;
    struct tar_entry entries[64];
    const char *why = tar_parse(tar, size, entries, 64, &count);
    CHECK(why == NULL, "valid archive rejected: %s", why);
    bool has_bin = false, has_file = false;
    for (size_t i = 0; why == NULL && i < count; i++) {
        if (strcmp(entries[i].path, "/bin") == 0 && entries[i].type == HY_TYPE_DIR) {
            has_bin = true;
        }
        if (strcmp(entries[i].path, "/etc/motd") == 0 && entries[i].type == HY_TYPE_FILE &&
            entries[i].size > 0) {
            has_file = true;
        }
    }
    CHECK(has_bin && has_file, "archive lacks /bin or /etc/motd");

    uint8_t *bad = malloc(size);
    struct {
        const char *label;
        size_t offset;
        uint8_t value;
    } corruptions[] = {
        { "magic", 257, 'X' },
        { "checksum digit", 149, '7' },
        { "name byte (checksum)", 0, 'Z' },
        { "size digit", 124 + 3, '9' },
        { "entry type symlink", 156, '2' },
    };
    for (size_t i = 0; i < sizeof corruptions / sizeof corruptions[0]; i++) {
        memcpy(bad, tar, size);
        bad[corruptions[i].offset] = corruptions[i].value;
        CHECK(tar_parse(bad, size, entries, 64, &count) != NULL, "corrupt %s accepted",
              corruptions[i].label);
    }
    CHECK(tar_parse(tar, 700, entries, 64, &count) != NULL, "truncated archive accepted");
    CHECK(tar_parse(tar, size, entries, 1, &count) != NULL, "too many entries accepted");
    free(bad);
    free(tar);
}

/* ---- FAT32 ---------------------------------------------------------- */

struct memdisk {
    struct blockdev dev;
    uint8_t *data;
    size_t size;
};

static int md_read(struct blockdev *d, uint64_t lba, uint32_t count, void *buf)
{
    struct memdisk *m = d->ctx;
    if (lba + count > d->sectors) {
        return -HY_EIO;
    }
    memcpy(buf, m->data + lba * SECTOR_SIZE, (size_t)count * SECTOR_SIZE);
    return 0;
}

static int md_write(struct blockdev *d, uint64_t lba, uint32_t count, const void *buf)
{
    struct memdisk *m = d->ctx;
    if (lba + count > d->sectors) {
        return -HY_EIO;
    }
    memcpy(m->data + lba * SECTOR_SIZE, buf, (size_t)count * SECTOR_SIZE);
    return 0;
}

static bool md_load(struct memdisk *m, const char *path)
{
    m->data = read_file(path, &m->size);
    if (m->data == NULL) {
        return false;
    }
    m->dev = (struct blockdev){ "mem", m->size / SECTOR_SIZE, md_read, md_write, m };
    return true;
}

static bool md_save(struct memdisk *m, const char *path)
{
    FILE *f = fopen(path, "wb");
    bool ok = f != NULL && fwrite(m->data, 1, m->size, f) == m->size;
    return (f != NULL && fclose(f) == 0) && ok;
}

static struct vnode *root_of(struct filesystem *fs)
{
    struct vnode *v = NULL;
    fs->root(fs, &v);
    return v;
}

static int lookup(struct vnode *dir, const char *name, struct vnode **out)
{
    return dir->fs->ops->lookup(dir, name, strlen(name), out);
}

static int create(struct vnode *dir, const char *name, uint32_t type, struct vnode **out)
{
    return dir->fs->ops->create(dir, name, strlen(name), type, out);
}

static int count_entries(struct vnode *dir)
{
    uint64_t cookie = 0;
    struct hy_dirent d;
    int n = 0, r;
    while ((r = dir->fs->ops->readdir(dir, &cookie, &d)) == 1) {
        n++;
    }
    return r < 0 ? r : n;
}

static void fill(uint8_t *buf, size_t n, uint32_t seed)
{
    for (size_t i = 0; i < n; i++) {
        buf[i] = (uint8_t)((i * 31 + seed) ^ (i >> 9));
    }
}

static void test_fat_volume(const char *label, struct memdisk *m)
{
    struct filesystem *fs;
    const char *why = fat32_mount(&m->dev, &fs);
    CHECK(why == NULL, "%s: mount failed: %s", label, why);
    if (why != NULL) {
        return;
    }
    const struct vnode_ops *ops = fs->ops;
    struct vnode *root = root_of(fs), *f, *dir, *g;

    CHECK(count_entries(root) == 0, "%s: fresh root not empty", label);

    /* Small file, case-insensitive lookup. */
    CHECK(create(root, "hello.txt", HY_TYPE_FILE, &f) == 0, "%s: create hello.txt", label);
    CHECK(ops->write(f, 0, "Hello, FAT32!\n", 14) == 14, "%s: write hello", label);
    vnode_put(f);
    CHECK(lookup(root, "HELLO.TXT", &f) == 0 && f->size == 14, "%s: lookup HELLO.TXT", label);
    char small[32] = { 0 };
    CHECK(ops->read(f, 0, small, sizeof small) == 14 && memcmp(small, "Hello, FAT32!\n", 14) == 0,
          "%s: read hello back", label);
    CHECK(ops->read(f, 14, small, 4) == 0, "%s: read at EOF returns 0", label);
    vnode_put(f);

    CHECK(create(root, "hello.txt", HY_TYPE_FILE, &f) == -HY_EEXIST, "%s: EEXIST", label);
    CHECK(create(root, "bad:name", HY_TYPE_FILE, &f) == -HY_EINVAL, "%s: EINVAL name", label);
    CHECK(lookup(root, "missing", &f) == -HY_ENOENT, "%s: ENOENT", label);

    /* Directory with a long name, multi-cluster file inside. */
    CHECK(create(root, "Documents Longs", HY_TYPE_DIR, &dir) == 0, "%s: mkdir", label);
    enum { BIG = 100000 };
    uint8_t *big = malloc(BIG), *back = malloc(BIG + 2000);
    fill(big, BIG, 7);
    CHECK(create(dir, "un fichier avec un nom long.txt", HY_TYPE_FILE, &f) == 0, "%s: create long",
          label);
    CHECK(ops->write(f, 0, big, BIG) == BIG, "%s: write 100000 bytes", label);
    vnode_put(f);
    CHECK(lookup(dir, "UN FICHIER AVEC UN NOM LONG.TXT", &f) == 0 && f->size == BIG,
          "%s: lookup long name", label);
    CHECK(ops->read(f, 0, back, BIG + 100) == BIG && memcmp(back, big, BIG) == 0,
          "%s: read 100000 bytes back", label);
    CHECK(ops->read(f, 4097, back, 3000) == 3000 && memcmp(back, big + 4097, 3000) == 0,
          "%s: unaligned read", label);

    /* Overwrite in the middle, append, write past the end (gap of zeros). */
    CHECK(ops->write(f, 500, "MIDDLE", 6) == 6, "%s: overwrite", label);
    CHECK(ops->write(f, BIG, "END", 3) == 3 && f->size == BIG + 3, "%s: append", label);
    CHECK(ops->write(f, BIG + 1000, "X", 1) == 1 && f->size == BIG + 1001, "%s: gap write", label);
    vnode_put(f);
    CHECK(lookup(dir, "un fichier avec un nom long.txt", &f) == 0 && f->size == BIG + 1001,
          "%s: size persisted", label);
    CHECK(ops->read(f, 0, back, BIG + 1001) == BIG + 1001, "%s: reread", label);
    bool zeros = true;
    for (int i = BIG + 3; i < BIG + 1000; i++) {
        zeros = zeros && back[i] == 0;
    }
    CHECK(memcmp(back + 500, "MIDDLE", 6) == 0 && memcmp(back + BIG, "END", 3) == 0 && zeros &&
              back[BIG + 1000] == 'X' && memcmp(back, big, 500) == 0,
          "%s: content after overwrite/append/gap", label);
    CHECK(ops->truncate(f, 0) == 0 && f->size == 0, "%s: truncate", label);
    vnode_put(f);
    CHECK(lookup(dir, "un fichier avec un nom long.txt", &f) == 0 && f->size == 0,
          "%s: truncation persisted", label);
    CHECK(ops->write(f, 0, "again", 5) == 5, "%s: write after truncate", label);
    vnode_put(f);

    /* Enough entries to grow the directory past one cluster. */
    for (int i = 0; i < 50; i++) {
        char name[32];
        snprintf(name, sizeof name, "file number %02d.dat", i);
        int r = create(dir, name, HY_TYPE_FILE, &g);
        CHECK(r == 0, "%s: create %s: %d", label, name, r);
        if (r == 0) {
            ops->write(g, 0, name, strlen(name));
            vnode_put(g);
        }
    }
    CHECK(count_entries(dir) == 51, "%s: 51 entries, got %d", label, count_entries(dir));
    CHECK(lookup(dir, "file number 49.dat", &g) == 0 && g->size == strlen("file number 49.dat"),
          "%s: last file", label);
    vnode_put(g);

    /* Unlink: non-empty directory refused, then emptied and removed. */
    CHECK(ops->unlink(root, "Documents Longs", strlen("Documents Longs")) == -HY_EEXIST,
          "%s: unlink non-empty dir refused", label);
    for (int i = 0; i < 25; i++) {
        char name[32];
        snprintf(name, sizeof name, "file number %02d.dat", i);
        CHECK(ops->unlink(dir, name, strlen(name)) == 0, "%s: unlink %s", label, name);
    }
    CHECK(count_entries(dir) == 26, "%s: 26 entries after unlinks", label);
    CHECK(create(dir, "reuses a deleted slot", HY_TYPE_FILE, &g) == 0, "%s: reuse", label);
    vnode_put(g);
    vnode_put(dir);
    vnode_put(root);
    fat32_unmount(fs);

    /* Remount: everything is still there. */
    why = fat32_mount(&m->dev, &fs);
    CHECK(why == NULL, "%s: remount: %s", label, why);
    root = root_of(fs);
    CHECK(lookup(root, "documents longs", &dir) == 0 && dir->type == HY_TYPE_DIR,
          "%s: dir after remount", label);
    CHECK(count_entries(dir) == 27, "%s: 27 entries after remount", label);
    CHECK(lookup(dir, "un fichier avec un nom long.txt", &f) == 0 && f->size == 5,
          "%s: file after remount", label);
    vnode_put(f);
    CHECK(create(root, "empty dir", HY_TYPE_DIR, &g) == 0, "%s: mkdir empty", label);
    vnode_put(g);
    CHECK(ops->unlink(root, "empty dir", 9) == 0, "%s: rmdir empty", label);
    CHECK(count_entries(root) == 2, "%s: root has 2 entries", label);
    vnode_put(dir);
    vnode_put(root);
    fat32_unmount(fs);
    free(big);
    free(back);
}

static void test_fat_full(const char *image)
{
    struct memdisk m;
    if (!md_load(&m, image)) {
        CHECK(false, "cannot load %s", image);
        return;
    }
    struct filesystem *fs;
    CHECK(fat32_mount(&m.dev, &fs) == NULL, "full: mount");
    struct vnode *root = root_of(fs), *f;
    CHECK(create(root, "fill", HY_TYPE_FILE, &f) == 0, "full: create");
    enum { CHUNK = 1 << 20 };
    uint8_t *chunk = calloc(1, CHUNK);
    int64_t r = 0;
    uint64_t total = 0;
    for (int i = 0; i < 2048 && (r = fs->ops->write(f, total, chunk, CHUNK)) == CHUNK; i++) {
        total += CHUNK;
    }
    if (r > 0) {
        total += (uint64_t)r;
        r = fs->ops->write(f, total, chunk, CHUNK);
    }
    CHECK(r == -HY_ENOSPC, "full: ENOSPC once the volume is full (got %lld)", (long long)r);
    CHECK(f->size == total && total > 30u * 1024 * 1024, "full: %llu bytes written",
          (unsigned long long)total);
    struct vnode *g;
    CHECK(create(root, "one more", HY_TYPE_FILE, &g) == 0 && fs->ops->write(g, 0, "x", 1) == -HY_ENOSPC,
          "full: no cluster for a new file");
    vnode_put(g);
    CHECK(fs->ops->unlink(root, "fill", 4) == 0, "full: unlink frees space");
    CHECK(lookup(root, "one more", &g) == 0 && fs->ops->write(g, 0, "x", 1) == 1,
          "full: write works again after freeing");
    vnode_put(g);
    vnode_put(f);
    vnode_put(root);
    fat32_unmount(fs);
    free(chunk);
    free(m.data);
}

static void test_fat_rejects(const char *image)
{
    struct memdisk m;
    if (!md_load(&m, image)) {
        return;
    }
    struct filesystem *fs;
    uint8_t *mbr = m.data;
    uint32_t start = mbr[454] | mbr[455] << 8 | mbr[456] << 16 | (uint32_t)mbr[457] << 24;
    uint8_t *bpb = m.data + (size_t)start * 512;

    uint8_t saved = bpb[13];
    bpb[13] = 3;
    CHECK(fat32_mount(&m.dev, &fs) != NULL, "rejects: 3 sectors per cluster accepted");
    bpb[13] = saved;
    bpb[22] = 1;
    CHECK(fat32_mount(&m.dev, &fs) != NULL, "rejects: FAT16 layout accepted");
    bpb[22] = 0;
    mbr[450] = 0x83;
    CHECK(fat32_mount(&m.dev, &fs) != NULL, "rejects: Linux partition type accepted");
    mbr[450] = 0x0C;
    CHECK(fat32_mount(&m.dev, &fs) == NULL, "rejects: restored image mounts");
    fat32_unmount(fs);
    free(m.data);
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: test_fs <mkfat32 image> <mkfs.fat image> <initramfs.tar>\n");
        return 2;
    }
    test_paths();
    test_tar(argv[3]);

    const char *labels[2] = { "mkfat32", "mkfs.fat" };
    for (int i = 0; i < 2; i++) {
        struct memdisk m;
        if (!md_load(&m, argv[1 + i])) {
            CHECK(false, "cannot load %s", argv[1 + i]);
            continue;
        }
        test_fat_volume(labels[i], &m);
        CHECK(md_save(&m, argv[1 + i]), "cannot save %s", argv[1 + i]);
        free(m.data);
    }
    test_fat_rejects(argv[1]);
    test_fat_full(argv[1]);

    CHECK(shim_live_allocations == 0, "%ld allocations not freed", shim_live_allocations);
    printf("fs tests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

/* The VFS calls this for IPC objects; host tests never create any. */
void ipc_object_release(enum file_kind kind, void *obj)
{
    (void)kind;
    (void)obj;
}
