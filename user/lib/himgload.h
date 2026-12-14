/* Load a .himg file into shared memory used as a heap (no malloc yet). */
#ifndef HYDROGEN_HIMGLOAD_H
#define HYDROGEN_HIMGLOAD_H

#include <hydrogen/himg.h>

/* Returns 0 and fills *hd and *pixels (all frames), or a negative error. */
long himg_load(const char *path, struct himg_header *hd, uint32_t **pixels);
/* Write one frame. */
long himg_save(const char *path, const uint32_t *pixels, uint32_t w, uint32_t h);
/* Page-granular allocation from shared memory (never freed before exit). */
void *page_alloc(uint64_t bytes);

#endif
