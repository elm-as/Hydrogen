#include "ipc/ipc.h"

#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "proc/proc.h"

#include <hydrogen/syscall.h>

/* ---- Shared memory -------------------------------------------------- */

struct shm *shm_create(size_t pages)
{
    if (pages == 0 || pages > SHM_MAX_PAGES) {
        return NULL;
    }
    struct shm *s = kzalloc(sizeof *s + pages * sizeof s->frames[0]);
    if (s == NULL) {
        return NULL;
    }
    s->refs = 1;
    s->pages = pages;
    for (size_t i = 0; i < pages; i++) {
        s->frames[i] = pmm_alloc();
        if (s->frames[i] == 0) {
            shm_put(s);
            return NULL;
        }
        memset(phys_to_virt(s->frames[i]), 0, PAGE_SIZE);
    }
    return s;
}

void shm_get(struct shm *s)
{
    s->refs++;
}

void shm_put(struct shm *s)
{
    if (--s->refs > 0) {
        return;
    }
    for (size_t i = 0; i < s->pages; i++) {
        if (s->frames[i] != 0) {
            pmm_free(s->frames[i]);
        }
    }
    kfree(s);
}

/* ---- Channels ------------------------------------------------------- */

bool chan_create(struct chan_end **a, struct chan_end **b)
{
    struct chan_end *x = kzalloc(sizeof *x);
    struct chan_end *y = kzalloc(sizeof *y);
    if (x == NULL || y == NULL) {
        kfree(x);
        kfree(y);
        return false;
    }
    x->refs = y->refs = 1;
    x->peer = y;
    y->peer = x;
    *a = x;
    *b = y;
    return true;
}

void chan_put(struct chan_end *e)
{
    if (--e->refs > 0) {
        return;
    }
    if (e->peer != NULL) {
        e->peer->peer = NULL;
        thread_wake(e->peer->reader); /* it now sees end of file */
        e->peer->reader = NULL;
        thread_wake(e->peer->writer);
        e->peer->writer = NULL;
    }
    while (e->count > 0) {
        struct chan_msg *m = &e->queue[e->head];
        if (m->file != NULL) {
            file_release(m->file);
        }
        e->head = (e->head + 1) % CHAN_QUEUE_LEN;
        e->count--;
    }
    kfree(e);
}

int chan_deliver(struct chan_end *e, const void *data, size_t len, struct file *file)
{
    if (len > CHAN_MSG_MAX) {
        return -HY_EINVAL;
    }
    if (e->count == CHAN_QUEUE_LEN) {
        return -HY_EAGAIN;
    }
    struct chan_msg *m = &e->queue[(e->head + e->count) % CHAN_QUEUE_LEN];
    m->len = (uint16_t)len;
    memcpy(m->data, data, len);
    m->file = file;
    e->count++;
    thread_wake(e->reader);
    e->reader = NULL;
    return 0;
}

int chan_send(struct chan_end *e, const void *data, size_t len, struct file *file)
{
    if (e->peer == NULL) {
        return -HY_EPIPE;
    }
    int r = chan_deliver(e->peer, data, len, file);
    if (r == -HY_EAGAIN) {
        e->peer->writer = sched_current();
    }
    return r;
}

int chan_recv(struct chan_end *e, struct chan_msg *out, bool *must_block)
{
    *must_block = false;
    if (e->count == 0) {
        if (e->peer == NULL && !e->listener) {
            return 0;
        }
        e->reader = sched_current();
        *must_block = true;
        return 0;
    }
    *out = e->queue[e->head];
    e->head = (e->head + 1) % CHAN_QUEUE_LEN;
    e->count--;
    /* Room again: let a writer blocked on this end retry. */
    thread_wake(e->writer);
    e->writer = NULL;
    return out->len;
}

bool chan_readable(const struct chan_end *e)
{
    return e->count > 0 || (e->peer == NULL && !e->listener);
}

/* ---- Services ------------------------------------------------------- */

#define SERVICE_MAX 8
#define SERVICE_NAME_MAX 31

static struct {
    char name[SERVICE_NAME_MAX + 1];
    struct file *listener;
    int owner;
} services[SERVICE_MAX];

static int find_service(const char *name, size_t len)
{
    for (int i = 0; i < SERVICE_MAX; i++) {
        if (services[i].listener != NULL && strlen(services[i].name) == len &&
            memcmp(services[i].name, name, len) == 0) {
            return i;
        }
    }
    return -1;
}

int service_register(const char *name, size_t len, struct file *listener, int owner_pid)
{
    if (len == 0 || len > SERVICE_NAME_MAX || listener->kind != FILE_CHAN) {
        return -HY_EINVAL;
    }
    if (find_service(name, len) >= 0) {
        return -HY_EEXIST;
    }
    for (int i = 0; i < SERVICE_MAX; i++) {
        if (services[i].listener == NULL) {
            memcpy(services[i].name, name, len);
            services[i].name[len] = '\0';
            services[i].listener = listener;
            services[i].owner = owner_pid;
            listener->refs++;
            ((struct chan_end *)listener->obj)->listener = true;
            return 0;
        }
    }
    return -HY_ENOMEM;
}

int service_connect(const char *name, size_t len, struct file **client_end)
{
    int i = find_service(name, len);
    if (i < 0) {
        return -HY_ENOENT;
    }
    struct chan_end *mine, *theirs;
    if (!chan_create(&mine, &theirs)) {
        return -HY_ENOMEM;
    }
    struct file *fm = kzalloc(sizeof *fm);
    struct file *ft = kzalloc(sizeof *ft);
    if (fm == NULL || ft == NULL) {
        kfree(fm);
        kfree(ft);
        chan_put(mine);
        chan_put(theirs);
        return -HY_ENOMEM;
    }
    *fm = (struct file){ .kind = FILE_CHAN, .obj = mine, .refs = 1, .flags = HY_O_RDWR };
    *ft = (struct file){ .kind = FILE_CHAN, .obj = theirs, .refs = 1, .flags = HY_O_RDWR };
    int r = chan_deliver(services[i].listener->obj, "connect", 8, ft);
    if (r != 0) {
        file_release(ft);
        file_release(fm);
        return r;
    }
    *client_end = fm;
    return 0;
}

void service_drop_owner(int pid)
{
    for (int i = 0; i < SERVICE_MAX; i++) {
        if (services[i].listener != NULL && services[i].owner == pid) {
            struct file *f = services[i].listener;
            services[i].listener = NULL;
            ((struct chan_end *)f->obj)->listener = false;
            file_release(f);
        }
    }
}

void ipc_object_release(enum file_kind kind, void *obj)
{
    if (kind == FILE_SHM) {
        shm_put(obj);
    } else if (kind == FILE_CHAN) {
        chan_put(obj);
    }
}
