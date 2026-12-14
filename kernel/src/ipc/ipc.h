#ifndef HYDROGEN_IPC_IPC_H
#define HYDROGEN_IPC_IPC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fs/vfs.h"

/* Shared memory, message channels and named services (ADR 0011). Every
 * object is reference counted; open file descriptions (struct file) and
 * mappings hold the references. All functions run with interrupts off
 * (system call context). */

#define CHAN_MSG_MAX   256
#define CHAN_QUEUE_LEN 32
#define SHM_MAX_PAGES  4096 /* 16 MiB */

struct thread;

struct shm {
    uint32_t refs;
    size_t pages;
    uint64_t frames[];
};

struct chan_msg {
    uint16_t len;
    uint8_t data[CHAN_MSG_MAX];
    struct file *file; /* carried descriptor, one reference */
};

struct chan_end {
    uint32_t refs;
    struct chan_end *peer;   /* NULL once the other end is closed */
    bool listener;           /* registered service: never sees end of file */
    struct chan_msg queue[CHAN_QUEUE_LEN];
    uint32_t head, count;
    struct thread *reader;   /* blocked in recv on this end */
    struct thread *writer;   /* blocked because this end's queue was full */
};

struct shm *shm_create(size_t pages);
void shm_get(struct shm *s);
void shm_put(struct shm *s);

/* New connected pair; each end starts with one reference. */
bool chan_create(struct chan_end **a, struct chan_end **b);
void chan_put(struct chan_end *e);

/* Queue a message on the peer of `e`. The message takes over `file`'s
 * reference on success. -HY_EPIPE if the peer is gone, -HY_EAGAIN if its
 * queue is full (the caller may block: e->peer->writer is set). */
int chan_send(struct chan_end *e, const void *data, size_t len, struct file *file);

/* Push straight into `e`'s own queue (used to deliver connections). */
int chan_deliver(struct chan_end *e, const void *data, size_t len, struct file *file);

/* Take the next message of `e`. Returns its length (message copied to
 * *out), 0 at end of file (no message and the peer is gone), or sets
 * *must_block (e->reader is set to the current thread). */
int chan_recv(struct chan_end *e, struct chan_msg *out, bool *must_block);

bool chan_readable(const struct chan_end *e);

/* Named services. register keeps a reference to `listener`. */
int service_register(const char *name, size_t len, struct file *listener, int owner_pid);
int service_connect(const char *name, size_t len, struct file **client_end);
void service_drop_owner(int pid);

#endif
