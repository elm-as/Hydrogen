/* Hydrogen system call ABI, version 1 (ADR 0008).
 *
 * Shared by the kernel and user programs: this file is the single source of
 * truth for call numbers and error codes. Numbers are append-only.
 *
 * Calling convention: `syscall` with the number in rax and arguments in
 * rdi, rsi, rdx, r10, r8, r9. Result in rax: >= 0 success, -HY_E* error.
 * rcx and r11 are clobbered. */
#ifndef HYDROGEN_SYSCALL_H
#define HYDROGEN_SYSCALL_H

#include <stdint.h>

#define HY_ABI_VERSION 1

#define HY_SYS_ABI_VERSION 0
#define HY_SYS_EXIT        1
#define HY_SYS_WRITE       2
#define HY_SYS_YIELD       3
#define HY_SYS_GETPID      4
#define HY_SYS_SLEEP_MS    5
/* H4: files. */
#define HY_SYS_OPEN        6
#define HY_SYS_READ        7
#define HY_SYS_CLOSE       8
#define HY_SYS_READDIR     9
#define HY_SYS_STAT        10

#define HY_SYS_SEEK        11
#define HY_SYS_MKDIR       12
#define HY_SYS_UNLINK      13
/* H5: programs (ADR 0010). */
#define HY_SYS_SPAWN       14
#define HY_SYS_WAIT        15
#define HY_SYS_GETPPID     16
#define HY_SYS_COUNT       17

/* open() flags (ADR 0009). */
#define HY_O_RDONLY  0x0
#define HY_O_WRONLY  0x1
#define HY_O_RDWR    0x2
#define HY_O_ACCMODE 0x3
#define HY_O_CREAT   0x40
#define HY_O_TRUNC   0x200
#define HY_O_APPEND  0x400

/* seek() whence. */
#define HY_SEEK_SET 0
#define HY_SEEK_CUR 1
#define HY_SEEK_END 2

/* File types in hy_dirent.type and hy_stat.type. */
#define HY_TYPE_FILE 1
#define HY_TYPE_DIR  2

#define HY_PATH_MAX 255
#define HY_NAME_MAX 59

struct hy_dirent {
    uint64_t inode;
    uint32_t type;
    char name[60];
};

struct hy_stat {
    uint64_t inode;
    uint64_t size;
    uint32_t type;
    uint32_t links;
};

/* Error codes (returned negated). */
#define HY_EPERM   1  /* operation not permitted */
#define HY_ENOENT  2  /* no such file or directory */
#define HY_EIO     5  /* input/output error */
#define HY_EBADF   9  /* bad file descriptor */
#define HY_ECHILD  10 /* no child process to wait for */
#define HY_ENOMEM  12 /* out of memory */
#define HY_EFAULT  14 /* bad user address */
#define HY_EEXIST  17 /* already exists */
#define HY_ENOTDIR 20 /* not a directory */
#define HY_EISDIR  21 /* is a directory */
#define HY_EINVAL  22 /* invalid argument */
#define HY_EMFILE  24 /* too many open files */
#define HY_ENOSPC  28 /* no space left */
#define HY_EROFS   30 /* read-only file system */
#define HY_ENAMETOOLONG 36
#define HY_ENOSYS  38 /* no such system call */

#endif
