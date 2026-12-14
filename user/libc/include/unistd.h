#ifndef HYLIBC_UNISTD_H
#define HYLIBC_UNISTD_H

#include <stddef.h>
#include <sys/types.h>

int access(const char *path, int mode);
int unlink(const char *path);
int rmdir(const char *path);
int usleep(unsigned usec);
unsigned sleep(unsigned sec);
ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int close(int fd);
int chdir(const char *path);
char *getcwd(char *buf, size_t size);
/* hylibc: turn `path` into an absolute path using the current directory
 * (the kernel only takes absolute paths). Returns out, or path itself if
 * it is already absolute. */
const char *__hylibc_path(const char *path, char *out, size_t size);
off_t lseek(int fd, off_t off, int whence);

#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 1

#endif
