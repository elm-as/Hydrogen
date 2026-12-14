/* Host-side tests for kernel/src/lib/elf.c, the user executable validator
 * (ADR 0008). A minimal valid image is built in memory, then corrupted one
 * field at a time; every corruption must be rejected. Files given on the
 * command line (the real user programs) must be accepted. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lib/elf.h"

static int failures, checks;

struct ehdr {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct phdr {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
};

/* Two segments: code (R X) at 0x400000, data (R W) at 0x401000. */
struct image {
    struct ehdr eh;
    struct phdr ph[3];
    uint8_t pad[8192];
};

static void build(struct image *im)
{
    memset(im, 0, sizeof *im);
    memcpy(im->eh.ident, "\177ELF", 4);
    im->eh.ident[4] = 2;
    im->eh.ident[5] = 1;
    im->eh.ident[6] = 1;
    im->eh.type = 2;
    im->eh.machine = 62;
    im->eh.version = 1;
    im->eh.entry = 0x400010;
    im->eh.phoff = offsetof(struct image, ph);
    im->eh.phentsize = sizeof(struct phdr);
    im->eh.phnum = 2;
    im->ph[0] = (struct phdr){ 1, 5, 0, 0x400000, 0x400000, 0x200, 0x200, 0x1000 };
    im->ph[1] = (struct phdr){ 1, 6, 0x1000, 0x401000, 0x401000, 0x100, 0x3000, 0x1000 };
}

#define EXPECT_OK(im, size)                                                  \
    do {                                                                     \
        struct elf_image out_;                                               \
        const char *why_ = elf_parse((im), (size), &out_);                   \
        checks++;                                                            \
        if (why_ != NULL) {                                                  \
            failures++;                                                      \
            printf("FAIL %s:%d: rejected: %s\n", __FILE__, __LINE__, why_);  \
        }                                                                    \
    } while (0)

#define EXPECT_REJECT(label, ...)                                            \
    do {                                                                     \
        struct image im_;                                                    \
        struct elf_image out_;                                               \
        build(&im_);                                                         \
        { struct image *im = &im_; (void)im; __VA_ARGS__; }                     \
        checks++;                                                            \
        if (elf_parse(&im_, sizeof im_, &out_) == NULL) {                    \
            failures++;                                                      \
            printf("FAIL %s:%d: accepted: %s\n", __FILE__, __LINE__, label); \
        }                                                                    \
    } while (0)

static void test_synthetic(void)
{
    struct image im;
    struct elf_image out;
    build(&im);
    EXPECT_OK(&im, sizeof im);

    elf_parse(&im, sizeof im, &out);
    checks++;
    if (out.segment_count != 2 || out.entry != 0x400010 || out.segments[1].memsz != 0x3000 ||
        out.segments[1].filesz != 0x100 || out.segments[0].flags != (ELF_SEG_R | ELF_SEG_X)) {
        failures++;
        printf("FAIL: parsed layout is wrong\n");
    }

    {
        build(&im);
        checks++;
        if (elf_parse(&im, 20, &out) == NULL) {
            failures++;
            printf("FAIL: accepted a 20-byte file\n");
        }
    }
    EXPECT_REJECT("bad magic", im->eh.ident[1] = 'X');
    EXPECT_REJECT("32-bit class", im->eh.ident[4] = 1);
    EXPECT_REJECT("big endian", im->eh.ident[5] = 2);
    EXPECT_REJECT("wrong machine", im->eh.machine = 3);
    EXPECT_REJECT("shared object", im->eh.type = 3);
    EXPECT_REJECT("phentsize", im->eh.phentsize = 40);
    EXPECT_REJECT("no program headers", im->eh.phnum = 0);
    EXPECT_REJECT("program headers past the end", im->eh.phoff = sizeof(struct image) - 8);
    EXPECT_REJECT("interpreter", { im->ph[2] = (struct phdr){ 3, 4, 0, 0, 0, 1, 1, 1 }; im->eh.phnum = 3; });
    EXPECT_REJECT("dynamic section", { im->ph[2] = (struct phdr){ 2, 4, 0, 0, 0, 1, 1, 1 }; im->eh.phnum = 3; });
    EXPECT_REJECT("writable and executable", im->ph[0].flags = 7);
    EXPECT_REJECT("below 0x400000", { im->ph[0].vaddr = 0x1000; im->eh.entry = 0x1010; });
    EXPECT_REJECT("in the kernel half", { im->ph[1].vaddr = 0xffffffff80001000ull; });
    EXPECT_REJECT("crosses the top of user space", { im->ph[1].vaddr = 0x00007ffffffff000ull; im->ph[1].memsz = 0x2000; });
    EXPECT_REJECT("vaddr + memsz wraps", { im->ph[1].memsz = UINT64_MAX - 0x1000; });
    EXPECT_REJECT("data past end of file", im->ph[1].filesz = im->ph[1].memsz = 0x100000);
    EXPECT_REJECT("offset + filesz wraps", { im->ph[1].offset = UINT64_MAX - 8; im->ph[1].filesz = 0x10; im->ph[1].vaddr = 0x401ff7; });
    EXPECT_REJECT("filesz > memsz", im->ph[1].filesz = 0x4000);
    EXPECT_REJECT("misaligned offset", im->ph[1].offset = 0x1004);
    EXPECT_REJECT("segments share a page", { im->ph[1].vaddr = 0x400800; im->ph[1].offset = 0x800; });
    EXPECT_REJECT("entry outside code", im->eh.entry = 0x401010);
    EXPECT_REJECT("entry in data only", { im->ph[0].flags = 4; });
}

static void test_files(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (f == NULL) {
            failures++;
            printf("FAIL: cannot open %s\n", argv[i]);
            continue;
        }
        static uint8_t buf[1 << 20];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        EXPECT_OK(buf, n);
    }
}

int main(int argc, char **argv)
{
    test_synthetic();
    test_files(argc, argv);
    printf("elf tests: %d checks, %d failures (%d real executables)\n", checks, failures, argc - 1);
    return failures == 0 ? 0 : 1;
}
