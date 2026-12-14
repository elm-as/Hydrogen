/* mkinitramfs: write a POSIX ustar archive for the Hydrogen initramfs
 * (ADR 0009).
 *
 * Usage: mkinitramfs <out.tar> <mtime> <entry>...
 *   entry is "dir:<path>" or "file:<path>=<host file>"
 *
 * Entries are written in the order given (the Makefile lists them
 * sorted), every header carries the same mtime, uid/gid 0 and fixed
 * modes, so the output only depends on the inputs. Host tool. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCK 512

static void octal(char *field, size_t width, uint64_t value)
{
    /* width - 1 digits then NUL */
    snprintf(field, width, "%0*llo", (int)(width - 1), (unsigned long long)value);
}

static int put_header(FILE *out, const char *path, char type, uint64_t size, uint64_t mtime)
{
    unsigned char h[BLOCK];
    memset(h, 0, BLOCK);
    size_t len = strlen(path);
    if (len == 0 || len >= 100) {
        fprintf(stderr, "mkinitramfs: path must be 1..99 bytes: %s\n", path);
        return -1;
    }
    memcpy(h, path, len);
    octal((char *)h + 100, 8, type == '5' ? 0755 : 0644);
    octal((char *)h + 108, 8, 0);
    octal((char *)h + 116, 8, 0);
    octal((char *)h + 124, 12, size);
    octal((char *)h + 136, 12, mtime);
    h[156] = (unsigned char)type;
    memcpy(h + 257, "ustar", 6);
    memcpy(h + 263, "00", 2);
    memcpy(h + 265, "root", 4);
    memcpy(h + 297, "root", 4);
    memset(h + 148, ' ', 8);
    unsigned sum = 0;
    for (int i = 0; i < BLOCK; i++) {
        sum += h[i];
    }
    snprintf((char *)h + 148, 8, "%06o", sum);
    h[155] = ' ';
    return fwrite(h, 1, BLOCK, out) == BLOCK ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: mkinitramfs <out.tar> <mtime> <dir:path | file:path=host>...\n");
        return 2;
    }
    uint64_t mtime = strtoull(argv[2], NULL, 10);
    FILE *out = fopen(argv[1], "wb");
    if (out == NULL) {
        perror(argv[1]);
        return 1;
    }
    unsigned char pad[BLOCK] = { 0 };
    for (int i = 3; i < argc; i++) {
        const char *a = argv[i];
        if (strncmp(a, "dir:", 4) == 0) {
            char path[128];
            snprintf(path, sizeof path, "%s/", a + 4);
            if (put_header(out, path, '5', 0, mtime) != 0) {
                return 1;
            }
        } else if (strncmp(a, "file:", 5) == 0) {
            const char *eq = strchr(a, '=');
            if (eq == NULL) {
                fprintf(stderr, "mkinitramfs: bad entry %s\n", a);
                return 2;
            }
            char path[128];
            snprintf(path, sizeof path, "%.*s", (int)(eq - a - 5), a + 5);
            FILE *in = fopen(eq + 1, "rb");
            if (in == NULL) {
                perror(eq + 1);
                return 1;
            }
            fseek(in, 0, SEEK_END);
            long size = ftell(in);
            fseek(in, 0, SEEK_SET);
            unsigned char *buf = malloc((size_t)size + 1);
            if (buf == NULL || fread(buf, 1, (size_t)size, in) != (size_t)size) {
                fprintf(stderr, "mkinitramfs: cannot read %s\n", eq + 1);
                return 1;
            }
            fclose(in);
            if (put_header(out, path, '0', (uint64_t)size, mtime) != 0 ||
                fwrite(buf, 1, (size_t)size, out) != (size_t)size ||
                fwrite(pad, 1, (BLOCK - size % BLOCK) % BLOCK, out) != (size_t)((BLOCK - size % BLOCK) % BLOCK)) {
                return 1;
            }
            free(buf);
        } else {
            fprintf(stderr, "mkinitramfs: bad entry %s\n", a);
            return 2;
        }
    }
    /* End of archive: two zero blocks. */
    if (fwrite(pad, 1, BLOCK, out) != BLOCK || fwrite(pad, 1, BLOCK, out) != BLOCK ||
        fclose(out) != 0) {
        fprintf(stderr, "mkinitramfs: write error\n");
        return 1;
    }
    return 0;
}
