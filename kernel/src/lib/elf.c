#include "lib/elf.h"

struct elf64_ehdr {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
};

struct elf64_phdr {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
};

#define ET_EXEC     2
#define EM_X86_64   62
#define PT_NULL     0
#define PT_LOAD     1
#define PT_DYNAMIC  2
#define PT_INTERP   3
#define PAGE        4096ull

static uint64_t page_down(uint64_t v) { return v & ~(PAGE - 1); }

/* a + b without wrapping; false on overflow. */
static bool add_ok(uint64_t a, uint64_t b, uint64_t *sum)
{
    *sum = a + b;
    return *sum >= a;
}

const char *elf_parse(const void *data, size_t size, struct elf_image *out)
{
    const uint8_t *bytes = data;
    struct elf64_ehdr eh;

    if (data == NULL || size < sizeof eh) {
        return "file too small for an ELF header";
    }
    /* Copy instead of casting: the module may not be aligned. */
    for (size_t i = 0; i < sizeof eh; i++) {
        ((uint8_t *)&eh)[i] = bytes[i];
    }
    if (eh.ident[0] != 0x7F || eh.ident[1] != 'E' || eh.ident[2] != 'L' || eh.ident[3] != 'F') {
        return "not an ELF file";
    }
    if (eh.ident[4] != 2) {
        return "not a 64-bit ELF file";
    }
    if (eh.ident[5] != 1) {
        return "not a little-endian ELF file";
    }
    if (eh.ident[6] != 1 || eh.version != 1) {
        return "unknown ELF version";
    }
    if (eh.machine != EM_X86_64) {
        return "not an x86-64 executable";
    }
    if (eh.type != ET_EXEC) {
        return "not a static executable (ET_EXEC)";
    }
    if (eh.phentsize != sizeof(struct elf64_phdr) || eh.phnum == 0) {
        return "bad program header table";
    }
    uint64_t ph_end;
    if (!add_ok(eh.phoff, (uint64_t)eh.phnum * sizeof(struct elf64_phdr), &ph_end) ||
        ph_end > size) {
        return "program header table outside the file";
    }

    out->entry = eh.entry;
    out->segment_count = 0;
    bool entry_in_code = false;

    for (uint16_t i = 0; i < eh.phnum; i++) {
        struct elf64_phdr ph;
        const uint8_t *src = bytes + eh.phoff + (uint64_t)i * sizeof ph;
        for (size_t b = 0; b < sizeof ph; b++) {
            ((uint8_t *)&ph)[b] = src[b];
        }

        if (ph.type == PT_INTERP || ph.type == PT_DYNAMIC) {
            return "dynamically linked executables are not supported";
        }
        if (ph.type != PT_LOAD) {
            continue;
        }
        if (ph.memsz == 0) {
            continue;
        }
        if (out->segment_count == ELF_MAX_SEGMENTS) {
            return "too many loadable segments";
        }
        if (ph.filesz > ph.memsz) {
            return "segment file size larger than memory size";
        }
        uint64_t file_end, mem_end;
        if (!add_ok(ph.offset, ph.filesz, &file_end) || file_end > size) {
            return "segment data outside the file";
        }
        if (!add_ok(ph.vaddr, ph.memsz, &mem_end) || ph.vaddr < ELF_USER_MIN ||
            mem_end > ELF_USER_TOP) {
            return "segment outside the user address range";
        }
        if ((ph.vaddr % PAGE) != (ph.offset % PAGE)) {
            return "segment offset and address are not congruent modulo the page size";
        }
        uint32_t flags = ph.flags & (ELF_SEG_R | ELF_SEG_W | ELF_SEG_X);
        if ((flags & ELF_SEG_W) && (flags & ELF_SEG_X)) {
            return "segment is both writable and executable (W^X)";
        }

        struct elf_segment *s = &out->segments[out->segment_count];
        s->vaddr = page_down(ph.vaddr);
        s->memsz = page_down(mem_end + PAGE - 1) - s->vaddr;
        s->data_offset = ph.offset;
        s->data_vaddr = ph.vaddr;
        s->filesz = ph.filesz;
        s->flags = flags;

        /* Segments may not share a page: each page gets one permission. */
        for (size_t j = 0; j < out->segment_count; j++) {
            const struct elf_segment *o = &out->segments[j];
            if (s->vaddr < o->vaddr + o->memsz && o->vaddr < s->vaddr + s->memsz) {
                return "loadable segments overlap or share a page";
            }
        }
        if ((flags & ELF_SEG_X) && eh.entry >= ph.vaddr && eh.entry < mem_end) {
            entry_in_code = true;
        }
        out->segment_count++;
    }

    if (out->segment_count == 0) {
        return "no loadable segment";
    }
    if (!entry_in_code) {
        return "entry point is not inside an executable segment";
    }
    return NULL;
}
