/* FAT32 filesystem, read and write (ADR 0009).
 *
 * The volume is the whole disk or the first MBR partition of type 0x0B or
 * 0x0C. Names: VFAT long names (ASCII subset) with generated 8.3 aliases.
 * All metadata changes are written through to the disk immediately. Both
 * FAT copies are kept identical. Built for the kernel and for the host
 * tests (tests/host/test_fat.c), so it only uses the blockdev interface,
 * the heap and memory/string helpers. */

#include "fs/fat32.h"

#include "fs/vfs.h"
#include "lib/string.h"
#include "mm/heap.h"

#define SEC 512
#define ENT 32
#define EOC 0x0FFFFFFFu
#define CLUSTER_MASK 0x0FFFFFFFu

#define ATTR_RO     0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_VOLUME 0x08
#define ATTR_DIR    0x10
#define ATTR_ARCH   0x20
#define ATTR_LFN    0x0F

/* No RTC driver yet: new entries are dated 2026-01-01 00:00 (ADR 0009). */
#define FIXED_DATE ((uint16_t)(((2026 - 1980) << 9) | (1 << 5) | 1))

struct fat_vol {
    struct filesystem fs;
    struct blockdev *dev;
    uint64_t part_lba;
    uint32_t spc;           /* sectors per cluster */
    uint32_t reserved;
    uint32_t nfats;
    uint32_t fat_size;      /* sectors per FAT */
    uint32_t data_start;    /* first data sector, relative to the volume */
    uint32_t root_cluster;
    uint32_t cluster_count;
    uint32_t fsinfo;
    uint32_t free_hint;
    uint32_t fat_cache_lba; /* sector of FAT 0 held in fat_cache */
    uint8_t fat_cache[SEC];
};

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static struct fat_vol *vol_of(struct vnode *v) { return v->fs->priv; }

static int rd(struct fat_vol *vol, uint64_t lba, void *buf)
{
    return vol->dev->read(vol->dev, vol->part_lba + lba, 1, buf);
}

static int wr(struct fat_vol *vol, uint64_t lba, const void *buf)
{
    return vol->dev->write(vol->dev, vol->part_lba + lba, 1, buf);
}

static uint64_t cluster_lba(struct fat_vol *vol, uint32_t cl)
{
    return vol->data_start + (uint64_t)(cl - 2) * vol->spc;
}

static uint32_t cluster_bytes(struct fat_vol *vol) { return vol->spc * SEC; }

static bool valid_cluster(struct fat_vol *vol, uint32_t cl)
{
    return cl >= 2 && cl < vol->cluster_count + 2;
}

/* ---- FAT ------------------------------------------------------------ */

static int fat_get(struct fat_vol *vol, uint32_t cl, uint32_t *out)
{
    uint32_t lba = vol->reserved + cl * 4 / SEC;
    if (lba != vol->fat_cache_lba) {
        int r = rd(vol, lba, vol->fat_cache);
        if (r != 0) {
            vol->fat_cache_lba = 0;
            return r;
        }
        vol->fat_cache_lba = lba;
    }
    *out = le32(vol->fat_cache + cl * 4 % SEC) & CLUSTER_MASK;
    return 0;
}

static int fat_set(struct fat_vol *vol, uint32_t cl, uint32_t value)
{
    uint8_t buf[SEC];
    uint32_t rel = cl * 4 / SEC;
    for (uint32_t i = 0; i < vol->nfats; i++) {
        uint32_t lba = vol->reserved + i * vol->fat_size + rel;
        int r = rd(vol, lba, buf);
        if (r != 0) {
            return r;
        }
        uint8_t *p = buf + cl * 4 % SEC;
        put32(p, (le32(p) & ~CLUSTER_MASK) | (value & CLUSTER_MASK));
        r = wr(vol, lba, buf);
        if (r != 0) {
            return r;
        }
        if (i == 0 && lba == vol->fat_cache_lba) {
            memcpy(vol->fat_cache, buf, SEC);
        }
    }
    return 0;
}

/* Keep the FSInfo free-cluster count and next-free hint in step with the
 * FAT when the volume has a valid FSInfo sector. */
static int fsinfo_adjust(struct fat_vol *vol, int64_t delta)
{
    if (vol->fsinfo == 0 || vol->fsinfo >= vol->reserved) {
        return 0;
    }
    uint8_t buf[SEC];
    int r = rd(vol, vol->fsinfo, buf);
    if (r != 0) {
        return r;
    }
    if (le32(buf) != 0x41615252u || le32(buf + 484) != 0x61417272u) {
        return 0;
    }
    uint32_t free_count = le32(buf + 488);
    if (free_count != 0xFFFFFFFFu) {
        put32(buf + 488, (uint32_t)((int64_t)free_count + delta));
    }
    put32(buf + 492, vol->free_hint);
    return wr(vol, vol->fsinfo, buf);
}

static bool is_end(uint32_t v) { return v >= 0x0FFFFFF8u; }

/* Next cluster in a chain; 0 at the end. Corrupt links read as -HY_EIO. */
static int fat_next(struct fat_vol *vol, uint32_t cl, uint32_t *next)
{
    uint32_t v;
    int r = fat_get(vol, cl, &v);
    if (r != 0) {
        return r;
    }
    if (is_end(v)) {
        *next = 0;
        return 0;
    }
    if (!valid_cluster(vol, v)) {
        return -HY_EIO;
    }
    *next = v;
    return 0;
}

static int zero_cluster(struct fat_vol *vol, uint32_t cl)
{
    uint8_t zero[SEC];
    memset(zero, 0, SEC);
    for (uint32_t s = 0; s < vol->spc; s++) {
        int r = wr(vol, cluster_lba(vol, cl) + s, zero);
        if (r != 0) {
            return r;
        }
    }
    return 0;
}

/* Allocate a zeroed cluster marked end-of-chain, linked after `prev`
 * when prev != 0. */
static int alloc_cluster(struct fat_vol *vol, uint32_t prev, uint32_t *out)
{
    uint32_t total = vol->cluster_count;
    for (uint32_t i = 0; i < total; i++) {
        uint32_t cl = 2 + (vol->free_hint - 2 + i) % total;
        uint32_t v;
        int r = fat_get(vol, cl, &v);
        if (r != 0) {
            return r;
        }
        if (v != 0) {
            continue;
        }
        if ((r = fat_set(vol, cl, EOC)) != 0 || (r = zero_cluster(vol, cl)) != 0) {
            return r;
        }
        if (prev != 0 && (r = fat_set(vol, prev, cl)) != 0) {
            return r;
        }
        vol->free_hint = cl + 1 < total + 2 ? cl + 1 : 2;
        *out = cl;
        return fsinfo_adjust(vol, -1);
    }
    return -HY_ENOSPC;
}

static int free_chain(struct fat_vol *vol, uint32_t cl)
{
    uint32_t guard = vol->cluster_count;
    int64_t freed = 0;
    while (valid_cluster(vol, cl) && guard-- > 0) {
        uint32_t next;
        int r = fat_next(vol, cl, &next);
        if (r != 0) {
            return r;
        }
        if ((r = fat_set(vol, cl, 0)) != 0) {
            return r;
        }
        freed++;
        cl = next;
    }
    return freed > 0 ? fsinfo_adjust(vol, freed) : 0;
}

/* Cluster number `n` of a chain, extending it when `extend` is set.
 * *out is 0 if the chain is shorter and extend is false. */
static int chain_nth(struct fat_vol *vol, uint32_t first, uint32_t n, bool extend, uint32_t *out)
{
    uint32_t cl = first;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t next;
        int r = fat_next(vol, cl, &next);
        if (r != 0) {
            return r;
        }
        if (next == 0) {
            if (!extend) {
                *out = 0;
                return 0;
            }
            if ((r = alloc_cluster(vol, cl, &next)) != 0) {
                return r;
            }
        }
        cl = next;
    }
    *out = cl;
    return 0;
}

/* ---- Directory entries ---------------------------------------------- */

/* Sector and byte offset of entry `index` of a directory. */
static int entry_pos(struct fat_vol *vol, uint32_t dir_first, uint32_t index, bool extend,
                     uint64_t *lba, uint32_t *off)
{
    uint32_t per_cluster = cluster_bytes(vol) / ENT;
    uint32_t cl;
    int r = chain_nth(vol, dir_first, index / per_cluster, extend, &cl);
    if (r != 0) {
        return r;
    }
    if (cl == 0) {
        return -HY_ENOENT;
    }
    uint32_t byte = (index % per_cluster) * ENT;
    *lba = cluster_lba(vol, cl) + byte / SEC;
    *off = byte % SEC;
    return 0;
}

static int entry_read(struct fat_vol *vol, uint32_t dir_first, uint32_t index, uint8_t *ent)
{
    uint64_t lba;
    uint32_t off;
    uint8_t buf[SEC];
    int r = entry_pos(vol, dir_first, index, false, &lba, &off);
    if (r == 0 && (r = rd(vol, lba, buf)) == 0) {
        memcpy(ent, buf + off, ENT);
    }
    return r;
}

static int entry_write(struct fat_vol *vol, uint32_t dir_first, uint32_t index, const uint8_t *ent)
{
    uint64_t lba;
    uint32_t off;
    uint8_t buf[SEC];
    int r = entry_pos(vol, dir_first, index, true, &lba, &off);
    if (r == 0 && (r = rd(vol, lba, buf)) == 0) {
        memcpy(buf + off, ent, ENT);
        r = wr(vol, lba, buf);
    }
    return r;
}

static uint8_t lfn_checksum(const uint8_t *short_name)
{
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) {
        sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + short_name[i]);
    }
    return sum;
}

static const uint8_t lfn_offsets[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

struct found {
    char name[256];
    size_t len;
    uint8_t ent[ENT];
    uint32_t first_index; /* first LFN entry, or the short entry */
    uint32_t short_index;
};

static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static void short_to_name(const uint8_t *e, struct found *f)
{
    size_t n = 0;
    bool low_base = e[12] & 0x08, low_ext = e[12] & 0x10;
    for (int i = 0; i < 8 && e[i] != ' '; i++) {
        char c = (i == 0 && e[0] == 0x05) ? (char)0xE5 : (char)e[i];
        c = (c & 0x80) ? '?' : c;
        f->name[n++] = low_base ? lower(c) : c;
    }
    if (e[8] != ' ') {
        f->name[n++] = '.';
        for (int i = 8; i < 11 && e[i] != ' '; i++) {
            char c = (e[i] & 0x80) ? '?' : (char)e[i];
            f->name[n++] = low_ext ? lower(c) : c;
        }
    }
    f->name[n] = '\0';
    f->len = n;
}

/* Walk a directory from entry `start`. For each live entry (not ".",
 * "..", volume labels or deleted) call fn; stop when it returns non-zero
 * and pass that value back. Returns 0 at the end of the directory. */
static int scan_dir(struct fat_vol *vol, uint32_t dir_first, uint32_t start,
                    int (*fn)(void *ctx, struct found *f), void *ctx)
{
    struct found f;
    uint16_t lfn[260];
    int lfn_count = 0;  /* LFN entries expected */
    int lfn_seen = 0;
    uint8_t lfn_sum = 0;
    uint32_t lfn_first = 0;
    uint32_t per_cluster = cluster_bytes(vol) / ENT;
    uint32_t cl = dir_first;
    uint8_t buf[SEC];

    for (uint32_t index = 0;; index++) {
        if (index > 0 && index % per_cluster == 0) {
            uint32_t next;
            int r = fat_next(vol, cl, &next);
            if (r != 0) {
                return r;
            }
            if (next == 0) {
                return 0;
            }
            cl = next;
        }
        uint32_t byte = (index % per_cluster) * ENT;
        if (byte % SEC == 0) {
            int r = rd(vol, cluster_lba(vol, cl) + byte / SEC, buf);
            if (r != 0) {
                return r;
            }
        }
        const uint8_t *e = buf + byte % SEC;
        if (e[0] == 0x00) {
            return 0;
        }
        if (e[0] == 0xE5) {
            lfn_count = 0;
            continue;
        }
        if ((e[11] & 0x3F) == ATTR_LFN) {
            int seq = e[0] & 0x1F;
            if (e[0] & 0x40) {
                lfn_count = seq;
                lfn_seen = 0;
                lfn_sum = e[13];
                lfn_first = index;
                for (int i = 0; i < 260; i++) {
                    lfn[i] = 0xFFFF;
                }
            }
            if (lfn_count == 0 || seq < 1 || seq > 20 || e[13] != lfn_sum ||
                seq != lfn_count - lfn_seen) {
                lfn_count = 0;
                continue;
            }
            for (int k = 0; k < 13; k++) {
                lfn[(seq - 1) * 13 + k] = le16(e + lfn_offsets[k]);
            }
            lfn_seen++;
            continue;
        }
        bool has_lfn = lfn_count > 0 && lfn_seen == lfn_count && lfn_checksum(e) == lfn_sum;
        lfn_count = 0;
        if ((e[11] & ATTR_VOLUME) || index < start) {
            continue;
        }
        if (e[0] == '.' && (e[1] == ' ' || (e[1] == '.' && e[2] == ' '))) {
            continue;
        }
        memcpy(f.ent, e, ENT);
        f.short_index = index;
        if (has_lfn) {
            size_t n = 0;
            while (n < 255 && lfn[n] != 0x0000 && lfn[n] != 0xFFFF) {
                f.name[n] = lfn[n] < 0x80 ? (char)lfn[n] : '?';
                n++;
            }
            f.name[n] = '\0';
            f.len = n;
            f.first_index = lfn_first;
        } else {
            short_to_name(e, &f);
            f.first_index = index;
        }
        int stop = fn(ctx, &f);
        if (stop != 0) {
            return stop;
        }
    }
}

static bool name_eq(const char *a, size_t alen, const char *b, size_t blen)
{
    if (alen != blen) {
        return false;
    }
    for (size_t i = 0; i < alen; i++) {
        if (lower(a[i]) != lower(b[i])) {
            return false;
        }
    }
    return true;
}

struct find_ctx {
    const char *name;
    size_t len;
    struct found *out;
};

static int find_cb(void *ctx, struct found *f)
{
    struct find_ctx *c = ctx;
    if (name_eq(f->name, f->len, c->name, c->len)) {
        *c->out = *f;
        return 1;
    }
    return 0;
}

static int find(struct fat_vol *vol, uint32_t dir_first, const char *name, size_t len,
                struct found *out)
{
    struct find_ctx c = { name, len, out };
    int r = scan_dir(vol, dir_first, 0, find_cb, &c);
    return r == 1 ? 0 : (r == 0 ? -HY_ENOENT : r);
}

static uint32_t ent_cluster(const uint8_t *e)
{
    return ((uint32_t)le16(e + 20) << 16 | le16(e + 26)) & CLUSTER_MASK;
}

static struct vnode *vnode_from(struct fat_vol *vol, uint32_t dir_first, const struct found *f)
{
    struct vnode *v = vnode_new(&vol->fs, (f->ent[11] & ATTR_DIR) ? HY_TYPE_DIR : HY_TYPE_FILE);
    if (v != NULL) {
        v->size = v->type == HY_TYPE_DIR ? 0 : le32(f->ent + 28);
        v->u.fat.first_cluster = ent_cluster(f->ent);
        v->u.fat.dir_cluster = dir_first;
        v->u.fat.entry_index = f->short_index;
        v->ino = ((uint64_t)dir_first << 32) | f->short_index;
    }
    return v;
}

/* Write size and first cluster of `v` back to its directory entry. */
static int sync_entry(struct vnode *v)
{
    struct fat_vol *vol = vol_of(v);
    if (v->u.fat.is_root) {
        return 0;
    }
    uint8_t e[ENT];
    int r = entry_read(vol, v->u.fat.dir_cluster, v->u.fat.entry_index, e);
    if (r != 0) {
        return r;
    }
    put16(e + 20, (uint16_t)(v->u.fat.first_cluster >> 16));
    put16(e + 26, (uint16_t)v->u.fat.first_cluster);
    put32(e + 28, v->type == HY_TYPE_DIR ? 0 : (uint32_t)v->size);
    return entry_write(vol, v->u.fat.dir_cluster, v->u.fat.entry_index, e);
}

/* ---- vnode operations ---------------------------------------------- */

static uint32_t dir_first_cluster(struct vnode *dir)
{
    return dir->u.fat.first_cluster;
}

static int f_lookup(struct vnode *dir, const char *name, size_t len, struct vnode **out)
{
    struct fat_vol *vol = vol_of(dir);
    struct found f;
    int r = find(vol, dir_first_cluster(dir), name, len, &f);
    if (r != 0) {
        return r;
    }
    *out = vnode_from(vol, dir_first_cluster(dir), &f);
    return *out != NULL ? 0 : -HY_ENOMEM;
}

/* Copy between `buf` and the file; buf == NULL with writing writes zeros. */
static int64_t transfer(struct vnode *v, uint64_t off, uint8_t *buf, const uint8_t *src,
                        uint64_t len, bool writing)
{
    struct fat_vol *vol = vol_of(v);
    uint32_t cb = cluster_bytes(vol);
    uint64_t done = 0;
    uint8_t sec[SEC];

    if (len == 0) {
        return 0;
    }
    if (writing && v->u.fat.first_cluster == 0) {
        uint32_t cl;
        int r = alloc_cluster(vol, 0, &cl);
        if (r != 0) {
            return r;
        }
        v->u.fat.first_cluster = cl;
    }
    uint32_t cl;
    int r = chain_nth(vol, v->u.fat.first_cluster, (uint32_t)(off / cb), writing, &cl);
    if (r != 0) {
        return r;
    }
    if (cl == 0) {
        return -HY_EIO; /* chain shorter than the file size */
    }

    while (done < len) {
        uint64_t pos = off + done;
        uint32_t in_cluster = (uint32_t)(pos % cb);
        if (in_cluster == 0 && done > 0) {
            uint32_t next;
            if ((r = fat_next(vol, cl, &next)) != 0) {
                return r;
            }
            if (next == 0) {
                if (!writing) {
                    return -HY_EIO;
                }
                if ((r = alloc_cluster(vol, cl, &next)) != 0) {
                    return done > 0 ? (int64_t)done : r;
                }
            }
            cl = next;
        }
        uint64_t lba = cluster_lba(vol, cl) + in_cluster / SEC;
        uint32_t so = in_cluster % SEC;
        uint32_t n = SEC - so;
        if (n > len - done) {
            n = (uint32_t)(len - done);
        }
        if (!writing) {
            if ((r = rd(vol, lba, sec)) != 0) {
                return r;
            }
            memcpy(buf + done, sec + so, n);
        } else {
            if (n != SEC && (r = rd(vol, lba, sec)) != 0) {
                return r;
            }
            if (src != NULL) {
                memcpy(sec + so, src + done, n);
            } else {
                memset(sec + so, 0, n);
            }
            if ((r = wr(vol, lba, sec)) != 0) {
                return r;
            }
        }
        done += n;
    }
    return (int64_t)done;
}

static int64_t f_read(struct vnode *v, uint64_t off, void *buf, uint64_t len)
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
    return transfer(v, off, buf, NULL, len, false);
}

static int64_t f_write(struct vnode *v, uint64_t off, const void *buf, uint64_t len)
{
    if (v->type != HY_TYPE_FILE) {
        return -HY_EISDIR;
    }
    if (off > 0xFFFFFFFFull || len > 0xFFFFFFFFull - off) {
        return -HY_ENOSPC; /* FAT32 files are limited to 4 GiB - 1 */
    }
    int64_t r;
    if (off > v->size) {
        /* The gap after the old end reads as zeros. */
        r = transfer(v, v->size, NULL, NULL, off - v->size, true);
        if (r < 0) {
            return r;
        }
        v->size = off;
    }
    r = transfer(v, off, NULL, buf, len, true);
    if (r > 0 && off + (uint64_t)r > v->size) {
        v->size = off + (uint64_t)r;
    }
    int s = sync_entry(v);
    return r < 0 ? r : (s != 0 ? s : r);
}

struct readdir_ctx {
    struct hy_dirent *out;
    uint64_t next;
    uint32_t dir_first;
};

static int readdir_cb(void *ctx, struct found *f)
{
    struct readdir_ctx *c = ctx;
    memset(c->out, 0, sizeof *c->out);
    c->out->inode = ((uint64_t)c->dir_first << 32) | f->short_index;
    c->out->type = (f->ent[11] & ATTR_DIR) ? HY_TYPE_DIR : HY_TYPE_FILE;
    size_t n = f->len < sizeof c->out->name - 1 ? f->len : sizeof c->out->name - 1;
    memcpy(c->out->name, f->name, n);
    c->next = f->short_index + 1;
    return 1;
}

static int f_readdir(struct vnode *dir, uint64_t *cookie, struct hy_dirent *out)
{
    struct readdir_ctx c = { out, 0, dir_first_cluster(dir) };
    if (*cookie > 0xFFFFFFFFull) {
        return 0;
    }
    int r = scan_dir(vol_of(dir), c.dir_first, (uint32_t)*cookie, readdir_cb, &c);
    if (r == 1) {
        *cookie = c.next;
    }
    return r;
}

static bool valid_lfn_char(char c)
{
    if ((unsigned char)c < 0x20 || (unsigned char)c >= 0x7F) {
        return false;
    }
    for (const char *bad = "\"*/:<>?\\|"; *bad != '\0'; bad++) {
        if (c == *bad) {
            return false;
        }
    }
    return true;
}

static bool valid_short_char(char c)
{
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        return true;
    }
    for (const char *ok = "!#$%&'()-@^_`{}~"; *ok != '\0'; ok++) {
        if (c == *ok) {
            return true;
        }
    }
    return false;
}

struct short_ctx {
    const uint8_t *name11;
};

static int short_taken_cb(void *ctx, struct found *f)
{
    struct short_ctx *c = ctx;
    return memcmp(f->ent, c->name11, 11) == 0 ? 1 : 0;
}

/* Generate a unique 8.3 alias "BASE~N.EXT" for a long name. */
static int make_short_name(struct fat_vol *vol, uint32_t dir_first, const char *name, size_t len,
                           uint8_t out[11])
{
    size_t dot = len;
    for (size_t i = len; i > 0; i--) {
        if (name[i - 1] == '.') {
            dot = i - 1;
            break;
        }
    }
    char base[8];
    size_t blen = 0;
    for (size_t i = 0; i < dot && blen < 6; i++) {
        char c = name[i];
        if (c == '.' || c == ' ') {
            continue;
        }
        c = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
        base[blen++] = valid_short_char(c) ? c : '_';
    }
    if (blen == 0) {
        base[blen++] = '_';
    }
    memset(out, ' ', 11);
    for (size_t i = dot + 1, k = 0; i < len && k < 3; i++) {
        char c = name[i];
        if (c == ' ') {
            continue;
        }
        c = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
        out[8 + k++] = (uint8_t)(valid_short_char(c) ? c : '_');
    }
    for (unsigned n = 1; n < 1000000; n++) {
        char num[8];
        size_t nl = 0;
        for (unsigned t = n; t > 0; t /= 10) {
            num[nl++] = (char)('0' + t % 10);
        }
        size_t keep = blen;
        if (keep > 7 - nl) {
            keep = 7 - nl;
        }
        memset(out, ' ', 8);
        memcpy(out, base, keep);
        out[keep] = '~';
        for (size_t k = 0; k < nl; k++) {
            out[keep + 1 + k] = (uint8_t)num[nl - 1 - k];
        }
        struct short_ctx c = { out };
        int r = scan_dir(vol, dir_first, 0, short_taken_cb, &c);
        if (r < 0) {
            return r;
        }
        if (r == 0) {
            return 0;
        }
    }
    return -HY_EEXIST;
}

/* Index of the first of `count` consecutive free entries, extending the
 * directory with new clusters when needed. */
static int find_free_run(struct fat_vol *vol, uint32_t dir_first, uint32_t count, uint32_t *start)
{
    uint32_t run = 0;
    uint8_t e[ENT];
    for (uint32_t index = 0; index < 65536; index++) {
        int r = entry_read(vol, dir_first, index, e);
        bool free_slot;
        if (r == -HY_ENOENT) {
            free_slot = true; /* past the chain: entry_write will extend it */
        } else if (r != 0) {
            return r;
        } else {
            free_slot = e[0] == 0x00 || e[0] == 0xE5;
        }
        run = free_slot ? run + 1 : 0;
        if (run == count) {
            *start = index + 1 - count;
            return 0;
        }
    }
    return -HY_ENOSPC; /* FAT directories hold at most 65536 entries */
}

static int f_create(struct vnode *dir, const char *name, size_t len, uint32_t type,
                    struct vnode **out)
{
    struct fat_vol *vol = vol_of(dir);
    uint32_t dir_first = dir_first_cluster(dir);
    if (len == 0 || len > HY_NAME_MAX || name[len - 1] == '.' || name[len - 1] == ' ') {
        return -HY_EINVAL;
    }
    for (size_t i = 0; i < len; i++) {
        if (!valid_lfn_char(name[i])) {
            return -HY_EINVAL;
        }
    }
    struct found existing;
    int r = find(vol, dir_first, name, len, &existing);
    if (r == 0) {
        return -HY_EEXIST;
    }
    if (r != -HY_ENOENT) {
        return r;
    }

    uint8_t short_name[11];
    if ((r = make_short_name(vol, dir_first, name, len, short_name)) != 0) {
        return r;
    }
    uint32_t lfn_entries = (uint32_t)((len + 12) / 13);
    uint32_t start;
    if ((r = find_free_run(vol, dir_first, lfn_entries + 1, &start)) != 0) {
        return r;
    }

    uint32_t first_cluster = 0;
    if (type == HY_TYPE_DIR) {
        if ((r = alloc_cluster(vol, 0, &first_cluster)) != 0) {
            return r;
        }
        uint8_t dots[2][ENT];
        memset(dots, 0, sizeof dots);
        memset(dots[0], ' ', 11);
        memset(dots[1], ' ', 11);
        dots[0][0] = '.';
        dots[1][0] = dots[1][1] = '.';
        uint32_t parent = dir->u.fat.is_root ? 0 : dir_first;
        for (int i = 0; i < 2; i++) {
            dots[i][11] = ATTR_DIR;
            put16(dots[i] + 16, FIXED_DATE);
            put16(dots[i] + 18, FIXED_DATE);
            put16(dots[i] + 24, FIXED_DATE);
        }
        put16(dots[0] + 20, (uint16_t)(first_cluster >> 16));
        put16(dots[0] + 26, (uint16_t)first_cluster);
        put16(dots[1] + 20, (uint16_t)(parent >> 16));
        put16(dots[1] + 26, (uint16_t)parent);
        if ((r = entry_write(vol, first_cluster, 0, dots[0])) != 0 ||
            (r = entry_write(vol, first_cluster, 1, dots[1])) != 0) {
            free_chain(vol, first_cluster);
            return r;
        }
    }

    uint8_t sum = lfn_checksum(short_name);
    for (uint32_t k = 0; k < lfn_entries; k++) {
        uint32_t seq = lfn_entries - k; /* stored last part first */
        uint8_t e[ENT];
        memset(e, 0, ENT);
        e[0] = (uint8_t)(seq | (k == 0 ? 0x40 : 0));
        e[11] = ATTR_LFN;
        e[13] = sum;
        for (int c = 0; c < 13; c++) {
            size_t pos = (seq - 1) * 13 + (size_t)c;
            uint16_t ch = pos < len ? (uint8_t)name[pos] : (pos == len ? 0x0000 : 0xFFFF);
            put16(e + lfn_offsets[c], ch);
        }
        if ((r = entry_write(vol, dir_first, start + k, e)) != 0) {
            return r;
        }
    }
    uint8_t e[ENT];
    memset(e, 0, ENT);
    memcpy(e, short_name, 11);
    e[11] = type == HY_TYPE_DIR ? ATTR_DIR : ATTR_ARCH;
    put16(e + 16, FIXED_DATE);
    put16(e + 18, FIXED_DATE);
    put16(e + 24, FIXED_DATE);
    put16(e + 20, (uint16_t)(first_cluster >> 16));
    put16(e + 26, (uint16_t)first_cluster);
    if ((r = entry_write(vol, dir_first, start + lfn_entries, e)) != 0) {
        return r;
    }

    struct found f;
    memcpy(f.ent, e, ENT);
    f.short_index = start + lfn_entries;
    f.first_index = start;
    *out = vnode_from(vol, dir_first, &f);
    return *out != NULL ? 0 : -HY_ENOMEM;
}

static int any_entry_cb(void *ctx, struct found *f)
{
    (void)ctx, (void)f;
    return 1;
}

static int f_unlink(struct vnode *dir, const char *name, size_t len)
{
    struct fat_vol *vol = vol_of(dir);
    uint32_t dir_first = dir_first_cluster(dir);
    struct found f;
    int r = find(vol, dir_first, name, len, &f);
    if (r != 0) {
        return r;
    }
    uint32_t first = ent_cluster(f.ent);
    if ((f.ent[11] & ATTR_DIR) && first != 0) {
        r = scan_dir(vol, first, 0, any_entry_cb, NULL);
        if (r < 0) {
            return r;
        }
        if (r == 1) {
            return -HY_EEXIST; /* directory not empty (no ENOTEMPTY yet) */
        }
    }
    for (uint32_t i = f.first_index; i <= f.short_index; i++) {
        uint8_t e[ENT];
        if ((r = entry_read(vol, dir_first, i, e)) != 0) {
            return r;
        }
        e[0] = 0xE5;
        if ((r = entry_write(vol, dir_first, i, e)) != 0) {
            return r;
        }
    }
    return first != 0 ? free_chain(vol, first) : 0;
}

static int f_truncate(struct vnode *v, uint64_t size)
{
    if (v->type != HY_TYPE_FILE) {
        return -HY_EISDIR;
    }
    if (size != 0) {
        return -HY_EINVAL; /* only truncation to empty is needed (O_TRUNC) */
    }
    struct fat_vol *vol = vol_of(v);
    uint32_t first = v->u.fat.first_cluster;
    v->u.fat.first_cluster = 0;
    v->size = 0;
    int r = sync_entry(v);
    if (r == 0 && first != 0) {
        r = free_chain(vol, first);
    }
    return r;
}

static const struct vnode_ops fat_ops = {
    .lookup = f_lookup,
    .read = f_read,
    .write = f_write,
    .readdir = f_readdir,
    .create = f_create,
    .unlink = f_unlink,
    .truncate = f_truncate,
};

static int f_root(struct filesystem *fs, struct vnode **out)
{
    struct fat_vol *vol = fs->priv;
    struct vnode *v = vnode_new(fs, HY_TYPE_DIR);
    if (v == NULL) {
        return -HY_ENOMEM;
    }
    v->ino = 1;
    v->u.fat.first_cluster = vol->root_cluster;
    v->u.fat.is_root = true;
    *out = v;
    return 0;
}

/* ---- Mount ---------------------------------------------------------- */

static const char *check_bpb(const uint8_t *b, uint64_t sectors_available, struct fat_vol *vol)
{
    if (b[510] != 0x55 || b[511] != 0xAA) {
        return "no boot signature";
    }
    if (le16(b + 11) != SEC) {
        return "sector size is not 512";
    }
    uint32_t spc = b[13];
    if (spc == 0 || (spc & (spc - 1)) != 0 || spc > 128) {
        return "bad sectors per cluster";
    }
    uint32_t reserved = le16(b + 14);
    uint32_t nfats = b[16];
    if (reserved == 0 || nfats == 0 || nfats > 2) {
        return "bad reserved sector or FAT count";
    }
    if (le16(b + 17) != 0 || le16(b + 22) != 0 || le16(b + 19) != 0) {
        return "FAT12/16 volume (only FAT32 is supported)";
    }
    uint32_t total = le32(b + 32);
    uint32_t fat_size = le32(b + 36);
    if (total == 0 || fat_size == 0 || total > sectors_available) {
        return "bad volume or FAT size";
    }
    uint64_t data_start = reserved + (uint64_t)nfats * fat_size;
    if (data_start >= total) {
        return "FATs larger than the volume";
    }
    uint32_t clusters = (uint32_t)((total - data_start) / spc);
    if (clusters < 65525) {
        return "too few clusters for FAT32";
    }
    if ((uint64_t)(clusters + 2) * 4 > (uint64_t)fat_size * SEC) {
        return "FAT too small for the cluster count";
    }
    uint32_t root = le32(b + 44);
    if (root < 2 || root >= clusters + 2) {
        return "bad root cluster";
    }
    vol->spc = spc;
    vol->reserved = reserved;
    vol->nfats = nfats;
    vol->fat_size = fat_size;
    vol->data_start = (uint32_t)data_start;
    vol->cluster_count = clusters;
    vol->root_cluster = root;
    vol->fsinfo = le16(b + 48);
    return NULL;
}

const char *fat32_mount(struct blockdev *dev, struct filesystem **out)
{
    uint8_t b[SEC];
    struct fat_vol *vol = kzalloc(sizeof *vol);
    if (vol == NULL) {
        return "out of memory";
    }
    vol->dev = dev;
    if (dev->read(dev, 0, 1, b) != 0) {
        kfree(vol);
        return "cannot read sector 0";
    }
    const char *why = NULL;
    if (memcmp(b + 82, "FAT32   ", 8) == 0) {
        why = check_bpb(b, dev->sectors, vol);
    } else if (b[510] == 0x55 && b[511] == 0xAA && (b[446 + 4] == 0x0B || b[446 + 4] == 0x0C)) {
        uint32_t start = le32(b + 446 + 8);
        uint32_t count = le32(b + 446 + 12);
        if (start == 0 || (uint64_t)start + count > dev->sectors) {
            why = "bad partition entry";
        } else if (dev->read(dev, start, 1, b) != 0) {
            why = "cannot read the partition boot sector";
        } else {
            vol->part_lba = start;
            why = check_bpb(b, count, vol);
        }
    } else {
        why = "no FAT32 volume (neither a FAT32 boot sector nor an MBR partition 0x0B/0x0C)";
    }
    if (why != NULL) {
        kfree(vol);
        return why;
    }
    vol->free_hint = 2;
    vol->fs = (struct filesystem){ .name = "fat32", .ops = &fat_ops, .root = f_root, .priv = vol };
    *out = &vol->fs;
    return NULL;
}

void fat32_unmount(struct filesystem *fs)
{
    kfree(fs->priv);
}

uint32_t fat32_cluster_bytes(struct filesystem *fs)
{
    return cluster_bytes(fs->priv);
}
