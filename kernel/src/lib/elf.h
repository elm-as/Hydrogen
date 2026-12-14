#ifndef HYDROGEN_LIB_ELF_H
#define HYDROGEN_LIB_ELF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Validation of user executables against the ADR 0008 program ABI. Pure
 * code (no memory mapping), so it is unit-tested on the host with
 * hand-crafted and corrupted files. */

#define ELF_MAX_SEGMENTS 16
#define ELF_USER_MIN     0x400000ull
#define ELF_USER_TOP     0x0000800000000000ull

#define ELF_SEG_R 4
#define ELF_SEG_W 2
#define ELF_SEG_X 1

struct elf_segment {
    uint64_t vaddr;   /* page aligned start of the mapping */
    uint64_t memsz;   /* bytes to map from vaddr, page-rounded */
    uint64_t data_offset; /* file offset of the first byte to copy */
    uint64_t data_vaddr;  /* where that byte goes */
    uint64_t filesz;  /* bytes to copy; the rest is zero */
    uint32_t flags;   /* ELF_SEG_* */
};

struct elf_image {
    uint64_t entry;
    size_t segment_count;
    struct elf_segment segments[ELF_MAX_SEGMENTS];
};

/* Check `data` (size bytes) and describe what to map. Returns NULL on
 * success, or a message explaining why the file is rejected. */
const char *elf_parse(const void *data, size_t size, struct elf_image *out);

#endif
