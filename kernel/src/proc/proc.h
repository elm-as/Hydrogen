#ifndef HYDROGEN_PROC_PROC_H
#define HYDROGEN_PROC_PROC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arch/x86_64/idt.h"
#include "mm/vmm.h"

/* Processes, threads and the round-robin scheduler (ADR 0008). */

#define PROC_NAME_MAX 32
#define PROC_MAX_FILES 16
#define PROC_MAX 64      /* processes, zombies included */
#define PROC_MAX_ARGS 32
#define PROC_ARGS_BYTES 4096
#define PROC_MAX_MAPS 32  /* shared memory mappings */

enum thread_state {
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_SLEEPING,
    THREAD_BLOCKED, /* waiting for an event (input, a child); see thread_wake */
    THREAD_DEAD,
};

struct file;

struct thread;

struct process {
    int pid;
    int ppid;         /* 0 for init */
    bool zombie;      /* exited, waiting to be collected by wait() */
    bool reaped;      /* zombie whose memory has been freed */
    struct thread *thread;
    char name[PROC_NAME_MAX];
    address_space_t space;
    int exit_status;
    struct file *files[PROC_MAX_FILES]; /* open file table (H4) */
    struct shm *maps[PROC_MAX_MAPS];     /* mapped shared memory (H6) */
    uint64_t map_base[PROC_MAX_MAPS];    /* where each one is mapped */
    uint64_t mmap_next;                  /* next free address for mappings */
};

struct thread {
    int tid;
    enum thread_state state;
    struct interrupt_frame *frame; /* saved state while not running */
    uint64_t kstack_top;
    size_t kstack_pages;
    uint64_t wake_tick;
    uint64_t poll_deadline; /* tick at which a pending poll() times out, 0 if none */
    struct process *process;       /* NULL for kernel threads */
    uint8_t *fpu;                  /* FXSAVE area, user threads only (ADR 0013) */
    struct thread *next;           /* circular list of all threads */
};

/* Adopt the running boot code as thread 0 (kernel thread, never exits) and
 * hook the scheduler to the timer. */
void sched_init(uint64_t boot_stack_top);

/* Turn on the FPU and SSE for user code and record the clean state new
 * threads start from (ADR 0013). */
void fpu_init(void);

struct thread *sched_current(void);

/* Save `frame` as the current thread's state, pick the next runnable thread
 * and return the frame to resume. Called with interrupts disabled. */
struct interrupt_frame *sched_switch(struct interrupt_frame *frame);

/* Create a process from an in-memory ELF image (ADR 0008 program ABI)
 * with the given arguments (ADR 0010). Returns its pid, or a negative
 * HY_E* code with *why set. */
int process_spawn(const char *name, const void *elf, size_t size, const char *const *argv,
                  size_t argc, int ppid, const char **why);

struct process *process_find(int pid);

/* End the current process with `status` and switch away. */
struct interrupt_frame *process_exit_current(struct interrupt_frame *frame, int status);

/* Free the memory of exited processes (they stay zombies until wait()).
 * Runs on the boot thread. Returns how many were freed. */
size_t process_reap(void);

/* Collect an exited child of the current process (pid or -1 for any).
 * Returns its pid, -HY_ECHILD, or 0 with *must_block set when children
 * exist but none has exited yet. */
int process_wait(int pid, int *status, bool *must_block);

/* Make a blocked thread runnable. Interrupts must be off. */
void thread_wake(struct thread *t);

/* Entries in the process table (zombies included). */
size_t process_count(void);

#endif
