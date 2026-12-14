/* mkfat32: create a disk image holding one FAT32 partition (ADR 0009).
 *
 * Usage: mkfat32 <image> <size-in-MiB>
 *
 * Layout: an MBR with one partition of type 0x0C starting at sector 2048
 * (1 MiB alignment, as Windows and Linux tools do), then a FAT32 volume
 * with 2 FATs, 32 reserved sectors, FSInfo at sector 1 and a backup boot
 * sector at 6. The output depends only on the arguments (fixed volume ID),
 * so builds stay reproducible. Host tool: uses the host C library. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEC 512
#define PART_START 2048u

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static int write_at(FILE *f, uint64_t lba, const void *buf, size_t sectors)
{
    if (fseek(f, (long long)lba * SEC, SEEK_SET) != 0) {
        return -1;
    }
    return fwrite(buf, SEC, sectors, f) == sectors ? 0 : -1;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: mkfat32 <image> <size-in-MiB>\n");
        return 2;
    }
    long mib = strtol(argv[2], NULL, 10);
    if (mib < 40 || mib > 1024) {
        fprintf(stderr, "mkfat32: size must be 40..1024 MiB (FAT32 needs >= 65525 clusters)\n");
        return 2;
    }
    uint32_t disk_sectors = (uint32_t)mib * 2048u;
    uint32_t total = disk_sectors - PART_START;
    uint32_t spc = mib <= 256 ? 1 : 8;
    uint32_t reserved = 32, nfats = 2;

    /* Microsoft's FAT size formula (FAT specification, section 3.5). */
    uint32_t tmp1 = total - reserved;
    uint32_t tmp2 = (256 * spc + nfats) / 2;
    uint32_t fat_size = (tmp1 + tmp2 - 1) / tmp2;
    uint32_t clusters = (total - reserved - nfats * fat_size) / spc;
    if (clusters < 65525) {
        fprintf(stderr, "mkfat32: only %u clusters, too small for FAT32\n", clusters);
        return 1;
    }

    FILE *f = fopen(argv[1], "wb");
    if (f == NULL) {
        perror(argv[1]);
        return 1;
    }
    uint8_t zero[SEC] = { 0 };
    uint8_t s[SEC];
    int bad = 0;

    /* Size the file, then write everything that is not zero. */
    bad |= write_at(f, disk_sectors - 1, zero, 1);

    memset(s, 0, SEC);
    uint8_t *pe = s + 446;
    pe[0] = 0x00;
    pe[1] = 0xFE; pe[2] = 0xFF; pe[3] = 0xFF; /* CHS start: use LBA */
    pe[4] = 0x0C;                               /* FAT32 with LBA */
    pe[5] = 0xFE; pe[6] = 0xFF; pe[7] = 0xFF;
    put32(pe + 8, PART_START);
    put32(pe + 12, total);
    put32(s + 440, 0x48594452u); /* disk signature "HYDR" */
    s[510] = 0x55;
    s[511] = 0xAA;
    bad |= write_at(f, 0, s, 1);

    memset(s, 0, SEC);
    s[0] = 0xEB; s[1] = 0x58; s[2] = 0x90;
    memcpy(s + 3, "HYDROGEN", 8);
    put16(s + 11, SEC);
    s[13] = (uint8_t)spc;
    put16(s + 14, (uint16_t)reserved);
    s[16] = (uint8_t)nfats;
    s[21] = 0xF8;
    put16(s + 24, 63);
    put16(s + 26, 255);
    put32(s + 28, PART_START);
    put32(s + 32, total);
    put32(s + 36, fat_size);
    put32(s + 44, 2);  /* root directory cluster */
    put16(s + 48, 1);  /* FSInfo sector */
    put16(s + 50, 6);  /* backup boot sector */
    s[64] = 0x80;
    s[66] = 0x29;
    put32(s + 67, 0x48594452u);
    memcpy(s + 71, "HYDROGEN   ", 11);
    memcpy(s + 82, "FAT32   ", 8);
    s[510] = 0x55;
    s[511] = 0xAA;
    bad |= write_at(f, PART_START, s, 1);
    bad |= write_at(f, PART_START + 6, s, 1);

    memset(s, 0, SEC);
    put32(s, 0x41615252u);
    put32(s + 484, 0x61417272u);
    put32(s + 488, clusters - 1); /* cluster 2 holds the root */
    put32(s + 492, 3);
    put32(s + 508, 0xAA550000u);
    bad |= write_at(f, PART_START + 1, s, 1);
    bad |= write_at(f, PART_START + 7, s, 1);

    memset(s, 0, SEC);
    put32(s, 0x0FFFFFF8u);
    put32(s + 4, 0x0FFFFFFFu);
    put32(s + 8, 0x0FFFFFFFu); /* root directory: one cluster */
    for (uint32_t i = 0; i < nfats; i++) {
        bad |= write_at(f, PART_START + reserved + i * fat_size, s, 1);
    }
    /* Root directory: the volume label entry, matching the boot sector. */
    memset(s, 0, SEC);
    memcpy(s, "HYDROGEN   ", 11);
    s[11] = 0x08;
    put16(s + 24, (uint16_t)(((2026 - 1980) << 9) | (1 << 5) | 1));
    bad |= write_at(f, PART_START + reserved + nfats * fat_size, s, 1);
    /* The rest of the FATs and of the root cluster are zero already. */

    if (fclose(f) != 0 || bad) {
        fprintf(stderr, "mkfat32: write error on %s\n", argv[1]);
        return 1;
    }
    printf("mkfat32: %s, %ld MiB, %u clusters of %u bytes\n", argv[1], mib, clusters, spc * SEC);
    return 0;
}
