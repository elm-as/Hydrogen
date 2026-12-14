#include "himgload.h"

#include "hy.h"

void *page_alloc(uint64_t bytes)
{
    long fd = hy_shm_create((size_t)((bytes + 4095) / 4096));
    if (fd < 0) {
        return NULL;
    }
    void *p = hy_shm_map((int)fd);
    hy_close((int)fd);
    return p;
}

static long read_all(long fd, void *buf, uint64_t len)
{
    uint64_t done = 0;
    while (done < len) {
        long n = hy_read((int)fd, (char *)buf + done, len - done);
        if (n <= 0) {
            return n < 0 ? n : -HY_EIO;
        }
        done += (uint64_t)n;
    }
    return 0;
}

long himg_load(const char *path, struct himg_header *hd, uint32_t **pixels)
{
    struct hy_stat st;
    long r = hy_stat(path, &st);
    if (r < 0) {
        return r;
    }
    long fd = hy_open(path, HY_O_RDONLY);
    if (fd < 0) {
        return fd;
    }
    r = read_all(fd, hd, sizeof *hd);
    if (r == 0 && !himg_valid(hd, st.size)) {
        r = -HY_EINVAL;
    }
    if (r == 0) {
        uint64_t bytes = st.size - sizeof *hd;
        *pixels = page_alloc(bytes);
        r = *pixels == NULL ? -HY_ENOMEM : read_all(fd, *pixels, bytes);
    }
    hy_close((int)fd);
    return r;
}

long himg_save(const char *path, const uint32_t *pixels, uint32_t w, uint32_t h)
{
    long fd = hy_open(path, HY_O_WRONLY | HY_O_CREAT | HY_O_TRUNC);
    if (fd < 0) {
        return fd;
    }
    struct himg_header hd = { HIMG_MAGIC, HIMG_VERSION, w, h, 1, 0 };
    long r = hy_write((int)fd, &hd, sizeof hd);
    uint64_t bytes = (uint64_t)w * h * 4, done = 0;
    while (r >= 0 && done < bytes) {
        uint64_t chunk = bytes - done > 65536 ? 65536 : bytes - done;
        r = hy_write((int)fd, (const char *)pixels + done, chunk);
        done += r > 0 ? (uint64_t)r : 0;
        if (r == 0) {
            r = -HY_EIO;
        }
    }
    hy_close((int)fd);
    return r < 0 ? r : 0;
}
