#include "fs/tar.h"

#include "fs/path.h"
#include "lib/string.h"

#define BLOCK 512

static bool parse_octal(const uint8_t *f, size_t n, uint64_t *out)
{
    uint64_t v = 0;
    size_t i = 0;
    while (i < n && f[i] == ' ') {
        i++;
    }
    size_t digits = 0;
    for (; i < n && f[i] >= '0' && f[i] <= '7'; i++, digits++) {
        if (v >> 61) {
            return false;
        }
        v = v * 8 + (uint64_t)(f[i] - '0');
    }
    for (; i < n; i++) {
        if (f[i] != ' ' && f[i] != '\0') {
            return false;
        }
    }
    *out = v;
    return digits > 0;
}

static bool all_zero(const uint8_t *b)
{
    for (size_t i = 0; i < BLOCK; i++) {
        if (b[i] != 0) {
            return false;
        }
    }
    return true;
}

static size_t field_len(const uint8_t *f, size_t n)
{
    size_t i = 0;
    while (i < n && f[i] != '\0') {
        i++;
    }
    return i;
}

const char *tar_parse(const void *data, size_t size, struct tar_entry *entries, size_t max,
                      size_t *count)
{
    const uint8_t *base = data;
    size_t off = 0;
    size_t n = 0;

    for (;;) {
        if (off + BLOCK > size) {
            return "archive ends without an end-of-archive block";
        }
        const uint8_t *h = base + off;
        if (all_zero(h)) {
            break;
        }
        if (memcmp(h + 257, "ustar", 5) != 0) {
            return "not a ustar header";
        }
        uint64_t sum_field, file_size;
        if (!parse_octal(h + 148, 8, &sum_field)) {
            return "bad checksum field";
        }
        uint64_t sum = 0;
        for (size_t i = 0; i < BLOCK; i++) {
            sum += (i >= 148 && i < 156) ? ' ' : h[i];
        }
        if (sum != sum_field) {
            return "header checksum mismatch";
        }
        if (!parse_octal(h + 124, 12, &file_size)) {
            return "bad size field";
        }
        uint32_t type;
        if (h[156] == '0' || h[156] == '\0') {
            type = HY_TYPE_FILE;
        } else if (h[156] == '5') {
            type = HY_TYPE_DIR;
            file_size = 0;
        } else {
            return "unsupported entry type (only files and directories)";
        }
        uint64_t data_off = off + BLOCK;
        if (file_size > size || data_off > size - file_size) {
            return "file data past the end of the archive";
        }

        /* Full name: prefix "/" name, made absolute and normalized. */
        char raw[HY_PATH_MAX + 2 + 255];
        size_t len = 0;
        raw[len++] = '/';
        size_t plen = field_len(h + 345, 155);
        memcpy(raw + len, h + 345, plen);
        len += plen;
        if (plen > 0) {
            raw[len++] = '/';
        }
        size_t nlen = field_len(h, 100);
        memcpy(raw + len, h, nlen);
        len += nlen;
        raw[len] = '\0';

        if (n < max && entries != NULL) {
            struct tar_entry *e = &entries[n];
            if (path_normalize(raw, e->path, sizeof e->path) != 0) {
                return "bad entry name";
            }
            if (e->path[1] == '\0') {
                return "entry names the root directory";
            }
            e->type = type;
            e->data = base + data_off;
            e->size = file_size;
        } else if (entries != NULL) {
            return "too many entries";
        }
        n++;
        off = data_off + ((file_size + BLOCK - 1) / BLOCK) * BLOCK;
    }
    *count = n;
    return NULL;
}
