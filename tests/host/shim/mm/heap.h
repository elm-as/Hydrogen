/* Host-test stand-in for kernel/src/mm/heap.h: the C library heap, with a
 * counter so tests can check that every allocation is freed. */
#ifndef HYDROGEN_TEST_SHIM_HEAP_H
#define HYDROGEN_TEST_SHIM_HEAP_H

#include <stdlib.h>

extern long shim_live_allocations;

static inline void *kmalloc(size_t size)
{
    void *p = malloc(size);
    if (p != NULL) {
        shim_live_allocations++;
    }
    return p;
}

static inline void *kzalloc(size_t size)
{
    void *p = calloc(1, size);
    if (p != NULL) {
        shim_live_allocations++;
    }
    return p;
}

static inline void kfree(void *p)
{
    if (p != NULL) {
        shim_live_allocations--;
    }
    free(p);
}

#endif
