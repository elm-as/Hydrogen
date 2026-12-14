#ifndef HYLIBC_FCNTL_H
#define HYLIBC_FCNTL_H

#define O_RDONLY 0x0
#define O_WRONLY 0x1
#define O_RDWR   0x2
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400
#define O_BINARY 0

int open(const char *path, int flags, ...);

#endif
