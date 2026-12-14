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

enum thread_state {
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_SLEEPING,
    THREAD_DEAD,
};

struct file;

struct process {
    int pid;
    char name[PROC_NAME_MAX];
    address_space_t space;
    int exit_status;
    struct file *files[PROC_MAX_FILES]; /* open file table (H4) */
};

struct thread {
    int tid;
    enum thread_state state;
    struct interrupt_frame *frame; /* saved state while not running */
    uint64_t kstack_top;
    size_t kstack_pages;
    uint64_t wake_tick;
    struct process *process;       /* NULL for kernel threads */
    struct thread *next;           /* circular list of all threads */
};

/* Adopt the running boot code as thread 0 (kernel thread, never exits) and
 * hook the scheduler to the timer. */
void sched_init(uint64_t boot_stack_top);

struct thread *sched_current(void);

/* Save `frame` as the current thread's state, pick the next runnable thread
 * and return the frame to resume. Called with interrupts disabled. */
struct interrupt_frame *sched_switch(struct interrupt_frame *frame);

/* Create a process from an in-memory ELF image (ADR 0008 program ABI).
 * Returns its pid, or a negative HY_E* code with *why set. */
int process_spawn(const char *name, const void *elf, size_t size, const char **why);

/* End the current process with `status` and switch away. */
struct interrupt_frame *process_exit_current(struct interrupt_frame *frame, int status);

/* Free dead threads and their processes. Must run on a thread that is not
 * being freed (the boot thread). Returns how many were freed. */
size_t process_reap(void);

/* User processes not yet reaped. */
size_t process_count(void);

#endif
