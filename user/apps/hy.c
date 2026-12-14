/* hy: run a program written in the Hydrogen language (ADR 0012).
 * Usage: hy <fichier.hy>
 * Exit status: 0, or 1 after a compile or runtime error. */

#include "himgload.h"
#include "hl.h"
#include "hy.h"

#define ARENA_CHUNK (1024 * 1024)
#define ARENA_LIMIT (32 * 1024 * 1024)

static uint8_t *chunk;
static size_t chunk_used, chunk_size, total;

void *hl_alloc(size_t size)
{
    size = (size + 15) & ~(size_t)15;
    if (chunk == NULL || chunk_used + size > chunk_size) {
        size_t want = size > ARENA_CHUNK ? size : ARENA_CHUNK;
        if (total + want > ARENA_LIMIT) {
            return NULL;
        }
        chunk = page_alloc(want); /* shared memory pages start zeroed */
        if (chunk == NULL) {
            return NULL;
        }
        chunk_used = 0;
        chunk_size = want;
        total += want;
    }
    void *p = chunk + chunk_used;
    chunk_used += size;
    return p;
}

void hl_output(const char *s, size_t len)
{
    hy_write(1, s, len);
}

long hl_input_line(char *buf, size_t max)
{
    long n = hy_read(0, buf, max);
    return n <= 0 ? -1 : n;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        hy_puts("usage : hy <fichier.hy>\n");
        return 1;
    }
    struct hy_stat st;
    long r = hy_stat(argv[1], &st);
    if (r < 0 || st.type != HY_TYPE_FILE) {
        hy_printf("hy : impossible d'ouvrir %s (erreur %ld)\n", argv[1], r < 0 ? -r : (long)HY_EISDIR);
        return 1;
    }
    char *src = hl_alloc(st.size + 1);
    long fd = hy_open(argv[1], HY_O_RDONLY);
    if (src == NULL || fd < 0) {
        hy_printf("hy : impossible de lire %s\n", argv[1]);
        return 1;
    }
    uint64_t done = 0;
    while (done < st.size) {
        long n = hy_read((int)fd, src + done, st.size - done);
        if (n <= 0) {
            break;
        }
        done += (uint64_t)n;
    }
    hy_close((int)fd);
    char err[256];
    struct hl_program *prog;
    if (hl_compile(src, done, &prog, err, sizeof err) != 0) {
        hy_printf("%s: %s\n", argv[1], err);
        return 1;
    }
    if (hl_run(prog, err, sizeof err) != 0) {
        hy_printf("%s\n", err);
        return 1;
    }
    return 0;
}
