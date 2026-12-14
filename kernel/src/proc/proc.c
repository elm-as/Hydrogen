#include "proc/proc.h"

#include "arch/x86_64/apic.h"
#include "arch/x86_64/cpu.h"
#include "arch/x86_64/gdt.h"
#include "arch/x86_64/percpu.h"
#include "console/console.h"
#include "fs/vfs.h"
#include "ipc/ipc.h"
#include "proc/syscall.h"
#include "lib/elf.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "panic.h"

#include <hydrogen/syscall.h>

#define USER_STACK_TOP   0x00007ffffffff000ull
#define USER_STACK_PAGES 16 /* 64 KiB, guard page below is left unmapped */
#define THREAD_KSTACK_PAGES 4

#define RFLAGS_IF 0x200u

static struct thread boot_thread;
static struct thread *current;
static int next_pid = 1;
static int next_tid = 1;

struct thread *sched_current(void)
{
    return current;
}

static void set_kernel_stack(uint64_t top)
{
    percpu0.kernel_rsp = top;
    tss_set_kernel_stack(top);
}

static struct interrupt_frame *on_tick(struct interrupt_frame *frame)
{
    return sched_switch(frame);
}

static struct interrupt_frame *on_user_fault(struct interrupt_frame *frame)
{
    struct process *p = current->process;
    klog("[proc] pid %d (%s) killed: exception %s at %p, address %p\n",
            p->pid, p->name, exception_name(frame->vector), (void *)frame->rip,
            (void *)read_cr2());
    return process_exit_current(frame, 128 + (int)frame->vector);
}

void sched_init(uint64_t boot_stack_top)
{
    boot_thread = (struct thread){
        .tid = 0,
        .state = THREAD_RUNNING,
        .kstack_top = boot_stack_top,
        .process = NULL,
        .next = &boot_thread,
    };
    current = &boot_thread;
    set_kernel_stack(boot_stack_top);
    user_fault_hook = on_user_fault;
    timer_tick_hook = on_tick;
    kprintf("[sched] round-robin scheduler on, %d ms slices\n", 1000 / TIMER_HZ);
}

static uint8_t fpu_clean[FPU_STATE_SIZE] __attribute__((aligned(16)));

void fpu_init(void)
{
    uint64_t cr0 = read_cr0();
    cr0 |= 1ull << 1;            /* MP: WAIT/FWAIT honour TS */
    cr0 &= ~(1ull << 2);         /* EM off: real FPU */
    cr0 &= ~(1ull << 3);         /* TS off: no lazy switching */
    write_cr0(cr0);
    write_cr4(read_cr4() | (1ull << 9) | (1ull << 10)); /* OSFXSR, OSXMMEXCPT */
    uint32_t mxcsr = 0x1F80;
    __asm__ volatile("fninit; ldmxcsr %0" : : "m"(mxcsr));
    fpu_save(fpu_clean);
}

struct interrupt_frame *sched_switch(struct interrupt_frame *frame)
{
    current->frame = frame;
    if (current->fpu != NULL) {
        fpu_save(current->fpu);
    }
    if (current->state == THREAD_RUNNING) {
        current->state = THREAD_READY;
    }

    uint64_t now = timer_ticks();
    struct thread *next = NULL;
    struct thread *t = current->next;
    for (;;) {
        if (t->state == THREAD_SLEEPING && now >= t->wake_tick) {
            t->state = THREAD_READY;
        }
        if (t->state == THREAD_READY) {
            next = t;
            break;
        }
        if (t == current) {
            break;
        }
        t = t->next;
    }
    if (next == NULL) {
        /* The boot thread never sleeps or dies, so this is a kernel bug. */
        panic("scheduler: no runnable thread");
    }

    next->state = THREAD_RUNNING;
    if (next->fpu != NULL && next != current) {
        fpu_restore(next->fpu);
    }
    current = next;
    set_kernel_stack(next->kstack_top);
    vmm_switch(next->process != NULL ? next->process->space : vmm_kernel_space());
    return next->frame;
}

static void insert_thread(struct thread *t)
{
    uint64_t flags = cpu_save_flags_cli();
    t->next = boot_thread.next;
    boot_thread.next = t;
    cpu_restore_flags(flags);
}

static bool map_user_page(address_space_t as, uint64_t va, uint32_t seg_flags, uint64_t *frame)
{
    *frame = pmm_alloc();
    if (*frame == 0) {
        return false;
    }
    uint64_t pte = PTE_USER;
    if (seg_flags & ELF_SEG_W) {
        pte |= PTE_WRITE;
    }
    if (!(seg_flags & ELF_SEG_X)) {
        pte |= PTE_NX;
    }
    if (!vmm_map(as, va, *frame, pte)) {
        pmm_free(*frame);
        return false;
    }
    return true;
}

static bool load_segments(address_space_t as, const uint8_t *file, const struct elf_image *img)
{
    for (size_t i = 0; i < img->segment_count; i++) {
        const struct elf_segment *s = &img->segments[i];
        for (uint64_t va = s->vaddr; va < s->vaddr + s->memsz; va += PAGE_SIZE) {
            uint64_t frame;
            if (!map_user_page(as, va, s->flags, &frame)) {
                return false;
            }
            /* Copy the part of [data_vaddr, data_vaddr + filesz) in this page;
             * the frame is already zeroed for the rest. */
            uint64_t from = s->data_vaddr > va ? s->data_vaddr : va;
            uint64_t data_end = s->data_vaddr + s->filesz;
            uint64_t to = data_end < va + PAGE_SIZE ? data_end : va + PAGE_SIZE;
            if (from < to) {
                memcpy((uint8_t *)phys_to_virt(frame) + (from - va),
                       file + s->data_offset + (from - s->data_vaddr), to - from);
            }
        }
    }
    return true;
}

/* Copy bytes into another address space through the direct map. */
static bool copy_to_space(address_space_t as, uint64_t va, const void *src, size_t n)
{
    const uint8_t *s = src;
    while (n > 0) {
        uint64_t flags;
        uint64_t pa = vmm_translate(as, va, &flags);
        if (pa == 0) {
            return false;
        }
        size_t chunk = PAGE_SIZE - (va & (PAGE_SIZE - 1));
        if (chunk > n) {
            chunk = n;
        }
        memcpy(phys_to_virt(pa), s, chunk);
        va += chunk;
        s += chunk;
        n -= chunk;
    }
    return true;
}

/* Map the stack and lay out argc, argv[], NULL, envp NULL (ADR 0008,
 * ADR 0010): strings at the top, then the 16-byte aligned vector. */
static bool setup_user_stack(address_space_t as, const char *const *argv, size_t argc,
                             uint64_t *rsp)
{
    for (uint64_t i = 0; i < USER_STACK_PAGES; i++) {
        uint64_t va = USER_STACK_TOP - (i + 1) * PAGE_SIZE;
        uint64_t frame;
        if (!map_user_page(as, va, ELF_SEG_R | ELF_SEG_W, &frame)) {
            return false;
        }
    }
    uint64_t sp = USER_STACK_TOP;
    uint64_t ptrs[PROC_MAX_ARGS + 3];
    for (size_t i = argc; i > 0; i--) {
        size_t len = strlen(argv[i - 1]) + 1;
        sp -= len;
        if (!copy_to_space(as, sp, argv[i - 1], len)) {
            return false;
        }
        ptrs[i] = sp; /* ptrs[0] is argc */
    }
    ptrs[0] = argc;
    ptrs[argc + 1] = 0; /* argv terminator */
    ptrs[argc + 2] = 0; /* envp terminator */
    size_t words = argc + 3;
    sp &= ~15ull;
    sp -= words * 8;
    sp &= ~15ull;
    if (!copy_to_space(as, sp, ptrs, words * 8)) {
        return false;
    }
    *rsp = sp;
    return true;
}

static struct process *procs[PROC_MAX];

struct process *process_find(int pid)
{
    for (int i = 0; i < PROC_MAX; i++) {
        if (procs[i] != NULL && procs[i]->pid == pid) {
            return procs[i];
        }
    }
    return NULL;
}

int process_spawn(const char *name, const void *elf, size_t size, const char *const *argv,
                  size_t argc, int ppid, const char **why)
{
    struct elf_image img;
    *why = elf_parse(elf, size, &img);
    if (*why != NULL) {
        return -HY_EINVAL;
    }
    if (argc > PROC_MAX_ARGS) {
        *why = "too many arguments";
        return -HY_EINVAL;
    }
    int slot = -1;
    for (int i = 0; i < PROC_MAX && slot < 0; i++) {
        if (procs[i] == NULL) {
            slot = i;
        }
    }
    if (slot < 0) {
        *why = "process table full";
        return -HY_ENOMEM;
    }

    struct process *p = kzalloc(sizeof *p);
    struct thread *t = kzalloc(sizeof *t);
    uint8_t *fpu = kzalloc(FPU_STATE_SIZE);
    address_space_t as = vmm_create_user_space();
    uint64_t kstack = vmm_alloc_kernel_stack(THREAD_KSTACK_PAGES);
    uint64_t user_rsp = 0;

    if (p == NULL || t == NULL || fpu == NULL || as == 0 || kstack == 0 ||
        !load_segments(as, elf, &img) || !setup_user_stack(as, argv, argc, &user_rsp)) {
        *why = "out of memory";
        if (as != 0) {
            vmm_destroy_user_space(as);
        }
        if (kstack != 0) {
            vmm_free_kernel_stack(kstack, THREAD_KSTACK_PAGES);
        }
        kfree(p);
        kfree(t);
        kfree(fpu);
        return -HY_ENOMEM;
    }

    p->pid = next_pid++;
    p->ppid = ppid;
    size_t n = strlen(name);
    if (n >= PROC_NAME_MAX) {
        n = PROC_NAME_MAX - 1;
    }
    memcpy(p->name, name, n);
    p->space = as;
    p->thread = t;
    p->mmap_next = USER_MMAP_BASE;

    /* The first run of the thread "returns" from this frame into ring 3. */
    struct interrupt_frame *f = (struct interrupt_frame *)(kstack - sizeof *f);
    memset(f, 0, sizeof *f);
    f->rip = img.entry;
    f->cs = GDT_USER_CODE;
    f->rflags = RFLAGS_IF;
    f->rsp = user_rsp;
    f->ss = GDT_USER_DATA;

    t->tid = next_tid++;
    t->state = THREAD_READY;
    t->frame = f;
    t->kstack_top = kstack;
    t->kstack_pages = THREAD_KSTACK_PAGES;
    t->process = p;
    t->fpu = fpu;
    memcpy(fpu, fpu_clean, FPU_STATE_SIZE);

    uint64_t flags = cpu_save_flags_cli();
    procs[slot] = p;
    cpu_restore_flags(flags);
    insert_thread(t);

    klog("[proc] pid %d (%s) created, entry %p\n", p->pid, p->name, (void *)img.entry);
    return p->pid;
}

void thread_wake(struct thread *t)
{
    if (t != NULL && t->state == THREAD_BLOCKED) {
        t->state = THREAD_READY;
    }
}

/* A parent blocked in wait() re-runs the call when one of its children
 * has been reaped; wake it so it checks again. */
static void wake_parent(struct process *child)
{
    struct process *parent = process_find(child->ppid);
    if (parent != NULL && !parent->zombie) {
        thread_wake(parent->thread);
    }
}

struct interrupt_frame *process_exit_current(struct interrupt_frame *frame, int status)
{
    struct process *p = current->process;
    ASSERT(p != NULL);
    if (p->pid == 1) {
        panic("init (pid 1) exited with status %d", status);
    }
    p->exit_status = status;
    p->zombie = true;
    current->state = THREAD_DEAD;
    for (int i = 0; i < PROC_MAX_FILES; i++) {
        if (p->files[i] != NULL) {
            file_release(p->files[i]);
            p->files[i] = NULL;
        }
    }
    /* The pages stay mapped until the reaper frees the address space;
     * nothing runs in it any more. */
    for (int i = 0; i < PROC_MAX_MAPS; i++) {
        if (p->maps[i] != NULL) {
            shm_put(p->maps[i]);
            p->maps[i] = NULL;
        }
    }
    service_drop_owner(p->pid);
    fb_release_owner(p->pid);
    /* Orphans go to init, which reaps them (ADR 0010). */
    for (int i = 0; i < PROC_MAX; i++) {
        if (procs[i] != NULL && procs[i]->ppid == p->pid) {
            procs[i]->ppid = 1;
            if (procs[i]->reaped) {
                wake_parent(procs[i]);
            }
        }
    }
    klog("[proc] pid %d (%s) exited with status %d\n", p->pid, p->name, status);
    return sched_switch(frame);
}

size_t process_reap(void)
{
    ASSERT(current == &boot_thread);
    size_t freed = 0;

    for (;;) {
        struct thread *victim = NULL;
        uint64_t flags = cpu_save_flags_cli();
        for (struct thread *prev = &boot_thread; prev->next != &boot_thread; prev = prev->next) {
            if (prev->next->state == THREAD_DEAD) {
                victim = prev->next;
                prev->next = victim->next;
                break;
            }
        }
        cpu_restore_flags(flags);
        if (victim == NULL) {
            return freed;
        }
        struct process *p = victim->process;
        vmm_free_kernel_stack(victim->kstack_top, victim->kstack_pages);
        vmm_destroy_user_space(p->space);
        kfree(victim->fpu);
        kfree(victim);

        /* The process stays a zombie (pid, status) until wait(). */
        flags = cpu_save_flags_cli();
        p->space = 0;
        p->thread = NULL;
        p->reaped = true;
        wake_parent(p);
        cpu_restore_flags(flags);
        freed++;
    }
}

int process_wait(int pid, int *status, bool *must_block)
{
    struct process *self = current->process;
    bool any_child = false;
    *must_block = false;
    for (int i = 0; i < PROC_MAX; i++) {
        struct process *c = procs[i];
        if (c == NULL || c->ppid != self->pid || (pid != -1 && c->pid != pid)) {
            continue;
        }
        any_child = true;
        if (c->reaped) {
            int found = c->pid;
            *status = c->exit_status;
            procs[i] = NULL;
            kfree(c);
            return found;
        }
    }
    if (!any_child) {
        return -HY_ECHILD;
    }
    *must_block = true;
    return 0;
}

size_t process_count(void)
{
    size_t n = 0;
    for (int i = 0; i < PROC_MAX; i++) {
        n += procs[i] != NULL;
    }
    return n;
}
