# Hydrogen

**An operating system built from the first instruction up.** No borrowed kernel and no black boxes: every layer, from UEFI boot to the compiler, belongs to the project and is meant to be read and understood line by line.

Hydrogen is an independent x86-64 operating system targeting UEFI systems. It boots directly on virtual or physical hardware and is not based on the Linux or BSD kernel.

## Current status
Milestones **H0 (foundation)**, **H1 (first boot)**, **H2 (kernel core)**, **H3 (user space)**, **H4 (storage)**, **H5 (userland)** and **H6 (graphics)** are done: a pinned toolchain builds a reproducible UEFI ISO; QEMU boots it through Limine; the kernel validates the boot information, logs to serial and to a framebuffer console, reports failures with `panic`/`ASSERT`, a source location and a backtrace; it runs on its own GDT/TSS/IDT, page tables (NX, write-protect, guard pages), physical frame allocator and heap, and takes 100 Hz local APIC timer interrupts. Static ELF64 programs from `user/` run in ring 3, each in its own address space, preempted by a round-robin scheduler, and talk to the kernel through the `syscall` ABI of ADR 0008; a program that faults is killed and the system keeps running. Programs are loaded from an initramfs mounted at `/`; a FAT32 volume on a VirtIO disk is mounted at `/data`, and programs list, read and write files there through the file system calls of ADR 0009. The kernel starts `/bin/init`, which runs the boot programs and then a shell driven by the PS/2 keyboard (French AZERTY by default, ADR 0010) with `ls`, `cat`, `mkdir`, `rm`, `write`, `echo` and `uname`. The `gui` command starts a desktop (ADR 0011): a user-space compositor with movable windows, a mouse cursor, a terminal window and a clock, talking to applications through shared memory and message channels.

![Hydrogen desktop](docs/images/h6-desktop.png) CPU exceptions are diagnosed by name, faulting address and cause. No other kernel functionality should be assumed to exist until it is implemented and tested.

## Quick start
```sh
make            # build/hydrogen.iso   (Windows: hmake from cmd/PowerShell)
make run        # boot it in QEMU with a persistent /data disk (build/disk.img)
make test       # every check, H0 to H6
```
On Windows: `hmake run` from PowerShell opens the QEMU window. Wait for the
`hydrogen$` prompt, click in the window and type `help`, or `gui` for the desktop (leave it with Ctrl+Alt+Backspace or "Quitter"). Files written
under `/data` stay in `build/disk.img` between runs; `hmake disk` makes a
fresh one.
Host setup: `docs/BUILDING.md`.

## Repository layout
| Path | Contents |
|---|---|
| `kernel/` | Kernel sources (freestanding C17) and linker script. Runs on Hydrogen. |
| `boot/` | Bootloader configuration. |
| `tools/` | Host scripts: dependency fetch, QEMU launch, tests. Run on the developer's machine. |
| `third_party/` | Unmodified external sources, each with version and license. |
| `docs/` | Architecture, roadmap, testing, ADRs. |
| `build/` | Generated outputs (ignored by git). |

## Documents
- `docs/ARCHITECTURE.md`: system architecture.
- `docs/ROADMAP.md`: milestone plan.
- `docs/BUILDING.md`: host setup, build, run, debug.
- `docs/TESTING.md`: verification strategy and recorded results.
- `docs/THIRD_PARTY.md`: external components, versions, licenses.
- `docs/DECISIONS-NEEDED.md`: unresolved decisions.
- `docs/adr/`: architecture decision records.
- `AGENTS.md`: persistent instructions for coding agents.

## Important
The use of a host operating system for editing, compiling and running QEMU does not make Hydrogen a hosted OS. The target kernel and user programs must execute on Hydrogen itself.
