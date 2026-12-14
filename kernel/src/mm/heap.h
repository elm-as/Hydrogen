#ifndef HYDROGEN_MM_HEAP_H
#define HYDROGEN_MM_HEAP_H

#include <stddef.h>

/* Kernel heap (ADR 0007): first-fit free list, 16-byte aligned blocks,
 * pages mapped on demand in the heap range. kfree(NULL) is a no-op;
 * freeing a pointer twice or one the heap does not own panics. */
void heap_init(void);
void *kmalloc(size_t size);
void *kzalloc(size_t size);
void kfree(void *ptr);

/* Bytes currently handed out (for leak checks in tests). */
size_t heap_used_bytes(void);
/* Frames the heap took to grow, its page tables included, used or not
 * (it never gives them back). */
size_t heap_pages(void);
/* Walk every block and check headers; panics on corruption. */
void heap_check(void);

#endif
