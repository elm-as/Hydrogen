/* hylibc: malloc. Memory comes from shared memory regions (no extra
 * system call): 4 MiB arenas, bigger requests get their own region.
 * Inside an arena, a first-fit free list with boundary tags; neighbours
 * are merged on free. Not thread-safe (Hydrogen programs are single
 * threaded). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "hy.h"

#define PAGE 4096u
#define ARENA_PAGES 1024u /* 4 MiB */
#define ALIGN 16u

struct block {
    size_t size;           /* whole block, header included; low bit: in use */
    size_t prev_size;      /* size of the block before, 0 for the first */
    struct block *next_free, *prev_free; /* only while free */
};

#define HDR 16u /* size and prev_size; the payload starts after them */
#define USED 1u
#define BIG_MAGIC 0xB16B16B16ull

static struct block *free_list;

static size_t bsize(const struct block *b) { return b->size & ~(size_t)USED; }
static struct block *after(struct block *b) { return (struct block *)(void *)((char *)b + bsize(b)); }

static void unlink_free(struct block *b)
{
    if (b->prev_free != NULL) {
        b->prev_free->next_free = b->next_free;
    } else {
        free_list = b->next_free;
    }
    if (b->next_free != NULL) {
        b->next_free->prev_free = b->prev_free;
    }
}

static void push_free(struct block *b)
{
    b->size &= ~(size_t)USED;
    b->prev_free = NULL;
    b->next_free = free_list;
    if (free_list != NULL) {
        free_list->prev_free = b;
    }
    free_list = b;
}

static void *map_pages(size_t pages)
{
    long fd = hy_shm_create(pages);
    if (fd < 0) {
        return NULL;
    }
    void *p = hy_shm_map((int)fd);
    hy_close((int)fd); /* the mapping keeps the memory */
    return p;
}

static int add_arena(void)
{
    char *a = map_pages(ARENA_PAGES);
    if (a == NULL) {
        return -1;
    }
    size_t total = (size_t)ARENA_PAGES * PAGE;
    /* One free block, then an end marker of size 0 that is "in use". */
    struct block *b = (struct block *)(void *)a;
    b->size = total - HDR;
    b->prev_size = 0;
    struct block *end = after(b);
    end->size = USED; /* size 0, in use */
    end->prev_size = bsize(b);
    push_free(b);
    return 0;
}

/* Big blocks: own region, header says how many pages. */
struct big {
    size_t pages;
    size_t magic;
};

void *malloc(size_t size)
{
    if (size == 0) {
        size = 1;
    }
    size_t need = (size + HDR + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    if (need < sizeof(struct block)) {
        need = sizeof(struct block);
    }
    if (need > (size_t)ARENA_PAGES * PAGE / 2) {
        size_t pages = (size + sizeof(struct big) + PAGE - 1) / PAGE;
        struct big *g = map_pages(pages);
        if (g == NULL) {
            return NULL;
        }
        g->pages = pages;
        g->magic = BIG_MAGIC;
        return g + 1;
    }
    for (int attempt = 0; attempt < 2; attempt++) {
        for (struct block *b = free_list; b != NULL; b = b->next_free) {
            if (bsize(b) < need) {
                continue;
            }
            unlink_free(b);
            size_t rest = bsize(b) - need;
            if (rest >= sizeof(struct block) + ALIGN) {
                b->size = need;
                struct block *r = after(b);
                r->size = rest;
                r->prev_size = need;
                after(r)->prev_size = rest;
                push_free(r);
            }
            b->size |= USED;
            return (char *)b + HDR;
        }
        if (add_arena() != 0) {
            return NULL;
        }
    }
    return NULL;
}

static int is_big(void *p)
{
    return ((uintptr_t)p & (PAGE - 1)) == sizeof(struct big) && ((struct big *)p - 1)->magic == BIG_MAGIC;
}

void free(void *p)
{
    if (p == NULL) {
        return;
    }
    if (is_big(p)) {
        hy_shm_unmap((struct big *)p - 1);
        return;
    }
    struct block *b = (struct block *)(void *)((char *)p - HDR);
    b->size &= ~(size_t)USED;
    struct block *n = after(b);
    if (!(n->size & USED)) {
        unlink_free(n);
        b->size += bsize(n);
    }
    if (b->prev_size != 0) {
        struct block *prev = (struct block *)(void *)((char *)b - b->prev_size);
        if (!(prev->size & USED)) {
            unlink_free(prev);
            prev->size += bsize(b);
            b = prev;
        }
    }
    after(b)->prev_size = bsize(b);
    push_free(b);
}

static size_t usable(void *p)
{
    if (is_big(p)) {
        return ((struct big *)p - 1)->pages * PAGE - sizeof(struct big);
    }
    return bsize((struct block *)(void *)((char *)p - HDR)) - HDR;
}

void *calloc(size_t n, size_t size)
{
    if (size != 0 && n > (size_t)-1 / size) {
        return NULL;
    }
    void *p = malloc(n * size);
    if (p != NULL) {
        memset(p, 0, n * size);
    }
    return p;
}

void *realloc(void *p, size_t size)
{
    if (p == NULL) {
        return malloc(size);
    }
    if (size == 0) {
        free(p);
        return NULL;
    }
    size_t have = usable(p);
    if (size <= have) {
        return p;
    }
    void *q = malloc(size);
    if (q != NULL) {
        memcpy(q, p, have);
        free(p);
    }
    return q;
}
