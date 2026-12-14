# ADR 0008: Processes, Scheduling, System Call ABI and User Program ABI

- **Status:** Accepted (2026-12-14)
- **Date:** 2026-12-14

## Context
H3 introduces user mode. The system call ABI and the user program format are the first interfaces that code outside the kernel depends on; changing them later breaks every program. the project rules require an ADR before implementing them.

## Decision

### Process and thread model
- A **process** owns an address space (its own PML4 whose upper half is shared with the kernel, ADR 0007), a process ID and an exit status.
- A **thread** owns a kernel stack (with guard page), a saved register frame and a state (ready, running, blocked, dead). H3 gives each process one thread; the structures allow more.
- Kernel threads exist too (idle thread, later workers).

### Scheduling
- Single CPU, preemptive round-robin. The 100 Hz APIC timer (ADR 0007) ends a time slice of one tick (10 ms).
- Context switches happen only on interrupt return: the timer handler returns the next thread's saved frame. `yield` and blocking calls use the same path.
- An idle thread runs `hlt` when nothing else is ready.
- No priorities yet. Decision 6 in `DECISIONS-NEEDED.md` is resolved by this ADR until a workload needs priorities.

### System call entry
- Instruction: `syscall` (MSRs `STAR`, `LSTAR`, `SFMASK`; `SFMASK` clears IF, DF and TF on entry).
- Number in `rax`. Arguments in `rdi`, `rsi`, `rdx`, `r10`, `r8`, `r9` (`r10` replaces `rcx`, which `syscall` overwrites).
- Result in `rax`. Values `>= 0` mean success. Values in `[-4095, -1]` are negated error codes (`HY_E*`, listed in `user/include/hydrogen/syscall.h`).
- Clobbered: `rax`, `rcx`, `r11`. All other registers are preserved.
- Every user pointer is checked before use: whole range below `0x0000800000000000`, every page mapped with the user bit (and write bit for buffers the kernel fills). A bad pointer returns `HY_EFAULT`; it never faults the kernel.

### Initial system calls
| No. | Name | Arguments | Result |
|---|---|---|---|
| 0 | `abi_version` | none | ABI version (1) |
| 1 | `exit` | status | does not return |
| 2 | `write` | fd, buf, len | bytes written; fd 1 and 2 go to the kernel console |
| 3 | `yield` | none | 0 |
| 4 | `getpid` | none | process ID |
| 5 | `sleep_ms` | ms | 0 |

Numbers are never reused. H4 appends file calls (`open`, `read`, `close`, `readdir`, ...) after these.

### User program ABI
- **Format:** ELF64, x86-64, `ET_EXEC`, statically linked. No `PT_INTERP`, no dynamic section: such files are rejected.
- **Load:** every `PT_LOAD` segment must lie entirely in `[0x400000, 0x0000800000000000)`, page-aligned in memory, with permissions from `p_flags` (W^X enforced: a segment cannot be both writable and executable).
- **Stack:** 64 KiB ending at `0x00007ffffffff000`, with an unmapped guard page below. At entry `rsp` is 16-byte aligned and points at `argc` (0 in H3), followed by a NULL `argv` terminator and a NULL `envp` terminator.
- **Entry state:** `rip = e_entry`, general registers zero, `rflags = IF`, `cs/ss` user selectors. No TLS yet (`fs` base 0).
- **Faults:** any CPU exception in user mode ends the process with a message naming the exception and address; the kernel keeps running.

### Where programs come from in H3
User programs live in `user/`, are built with the same pinned Clang for `x86_64-unknown-none-elf` with a small project-owned runtime (`crt0.S` and syscall wrappers), and are loaded as Limine modules (`/boot/modules/*.elf`). H4 replaces this with an initramfs and a VFS.

## Alternatives considered
- **`int 0x80` instead of `syscall`.** Slower and needs an IDT gate with DPL 3; `syscall` is the x86-64 norm. Vector `0x80` stays reserved.
- **Linux syscall numbers.** Would invite treating Hydrogen as Linux-compatible, which it is not. Hydrogen numbers are its own.
- **Position-independent executables.** Not needed until address-space randomization is planned.

## Consequences
- Programs built against ABI version 1 keep working as long as numbers and semantics are only appended.
- Context switches on interrupt return keep the scheduler simple but mean a blocked thread always passes through an interrupt frame.
- SMP will require per-CPU kernel stacks and scheduler queues.
