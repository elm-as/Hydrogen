/* H3 protection test: the kernel must refuse bad pointers with EFAULT,
 * unknown calls with ENOSYS, and kill this process (not itself) when it
 * touches kernel memory directly. */
#include "hy.h"

static int failures;

static void expect(const char *what, long got, long want)
{
    if (got != want) {
        hy_printf("[badptr] FAIL %s: got %ld, want %ld\n", what, got, want);
        failures++;
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    expect("abi version", hy_abi_version(), HY_ABI_VERSION);
    expect("write from kernel address", hy_write(1, (void *)0xffffffff80000000ull, 16), -HY_EFAULT);
    expect("write from unmapped page", hy_write(1, (void *)0x1000, 4), -HY_EFAULT);
    expect("write range crossing into kernel half",
           hy_write(1, (void *)0x00007ffffffffff0ull, 64), -HY_EFAULT);
    expect("write to bad fd", hy_write(5, "x", 1), -HY_EBADF);
    expect("unknown system call", hy_syscall0(999), -HY_ENOSYS);
    if (failures != 0) {
        return 1;
    }
    hy_printf("[badptr] bad pointers rejected with EFAULT, unknown call ENOSYS\n");
    hy_printf("[badptr] now reading kernel memory, expecting to be killed\n");
    volatile uint64_t v = *(volatile uint64_t *)0xffffffff80000000ull;
    hy_printf("[badptr] FAIL: read kernel memory (%llx)\n", (unsigned long long)v);
    return 1;
}
