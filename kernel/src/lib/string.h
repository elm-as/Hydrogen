#ifndef HYDROGEN_LIB_STRING_H
#define HYDROGEN_LIB_STRING_H

#include <stdbool.h>
#include <stddef.h>

void *memcpy(void *restrict dst, const void *restrict src, size_t n);
void *memset(void *dst, int value, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
/* True if the n bytes at s are exactly the NUL-terminated string lit. */
bool str_eq_n(const char *s, size_t n, const char *lit);

#endif
