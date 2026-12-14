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

#define HY_SYS_COUNT       11

/* Error codes (returned negated). */
#define HY_EPERM   1  /* operation not permitted */
#define HY_ENOENT  2  /* no such file or directory */
#define HY_EIO     5  /* input/output error */
#define HY_EBADF   9  /* bad file descriptor */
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
