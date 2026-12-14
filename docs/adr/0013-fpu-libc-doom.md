# ADR 0013: FPU state, a small C library, and DOOM

- **Status:** Accepted (2026-12-14)
- **Date:** 2026-12-14
- **Refines:** ADR 0005 (DOOM as an integration test)

## Context
H8 asks that a user launch DOOM, go through the menus, play a level and exit cleanly, with legally distributable data (ROADMAP, ADR 0005). Three things are missing:
1. User programs are built with `-mno-sse` and the kernel never saves the FPU/SSE registers, so no program may use floating point (issue #7). DoomGeneric and the C code it pulls in assume a normal x86-64 C environment, where SSE is always present.
2. There is no C library: no `malloc`, `printf`, `fopen`, string functions.
3. There is no DOOM code or game data in the project.

## Decision

### 1. FPU and SSE for every thread (kernel, ABI addition)
- At boot: CR0.MP = 1, CR0.EM = 0, CR4.OSFXSR = 1, CR4.OSXMMEXCPT = 1, then `fninit`. The kernel itself keeps building with `-mno-sse`, so only user code touches these registers.
- Each thread gets a 512-byte, 16-byte aligned FXSAVE area. On every context switch the outgoing thread runs `fxsave` and the incoming one runs `fxrstor` (eager switching: simple and predictable; lazy switching can come later if it matters).
- New threads start from a clean state (default MXCSR 0x1F80, x87 control word 0x37F).
- User programs are built with SSE allowed from now on. This extends the ABI of ADR 0008: "the FPU/SSE state belongs to the thread and is preserved across preemption and system calls".
- Test: two programs compute long floating-point sums at the same time and must get exact expected results; one more checks MXCSR and the x87 control word at start.

### 2. hylibc, a small project-owned C library (user space)
- `user/libc/`: the subset DOOM and later ports need, written for Hydrogen: `string.h`, `ctype.h`, `stdlib.h` (`malloc`/`calloc`/`realloc`/`free`, `atoi`, `abs`, `qsort`, `exit`), `stdio.h` (`printf` family over the existing format engine, `FILE` with `fopen`/`fread`/`fwrite`/`fseek`/`ftell`/`fclose` over the file calls), `math.h` (the few functions needed), `strings.h` (`strcasecmp`), `errno.h`.
- `malloc` takes memory from shared memory pages (no new system call): blocks of 1 MiB and more, with size classes and a free list inside.
- It is linked only into programs that ask for it (DOOM first). Native Hydrogen programs keep using `hy.h`.
- Host tests for the allocator and the formatting functions.

### 3. DOOM: DoomGeneric plus Freedoom
- **Engine:** DoomGeneric (https://github.com/ozkl/doomgeneric), pinned to one commit, unmodified, in `third_party/doomgeneric/`. **License: GPL-2.0.** It becomes the separate program `/bin/doom`. The Hydrogen kernel and the other programs do not include any of it.
- **Platform layer:** `user/apps/doom/doomgeneric_hydrogen.c`, written for Hydrogen and under GPL-2.0 too since it links with the engine: a 640x400 window through the compositor (the 320x200 picture scaled twice), keys from window events (arrows, Ctrl to fire, Space to open, Enter, Escape, the letters), time with `uptime_ms`, sleep with `sleep_ms`. No sound for now.
- **Game data:** Freedoom Phase 1 (https://freedoom.github.io), **BSD-3-Clause**. The release archive is downloaded by `tools/fetch-freedoom.sh` into `build/deps/` with a pinned SHA-256, like Limine; it is not stored in the repository. `freedoom1.wad` (about 28 MiB) goes into the initramfs as `/usr/share/doom/freedoom1.wad`.
- **Launch:** a "DOOM" button in the desktop bar, or `doom` from the terminal window.
- Both licenses go in `docs/THIRD_PARTY.md`.

## Acceptance (H8)
- FPU test above passes, and every earlier test still passes with SSE enabled.
- Host tests for hylibc.
- In QEMU (`test-doom`): DOOM starts from the bar, the screenshot shows its title screen; Enter keys start a new game and the screenshot changes to the level; arrow keys move the player (the picture changes); Escape, the quit menu entry and `y` close it; its window is gone, and the kernel leak check after the session reports 0 frames and 0 heap bytes.

## Consequences
- Floating point becomes available to all user programs (and later to `reel` in the Hydrogen language).
- The ISO grows by about 30 MiB because of the WAD.
- License: the owner chose the GPL for Hydrogen. The repository is under GPL-3.0-or-later (`LICENSE`). DoomGeneric is "GPL version 2 or any later version", so `/bin/doom` is distributed under GPL-3.0-or-later as a whole.

## Implementation notes (2026-12-14)
- FPU: `fpu_init()` at boot, 512-byte FXSAVE area per user thread, eager `fxsave64`/`fxrstor64` in `sched_switch`. User programs are built with SSE; `crt0` aligns the stack to 16 bytes. `fputest` (two processes, two rounding modes, exact sums computed on the host) runs at boot and `test-user` checks it.
- hylibc: `user/libc/` (string, ctype, stdio with its own formatter and `sscanf`, stdlib, a small POSIX subset, math, malloc). One addition to the plan: a per-process current directory in the library (`chdir`, `getcwd`, relative paths turned absolute before reaching the kernel), because DoomGeneric hard-codes `.` for its settings. `/bin/doom` does `chdir("/data")`, so its save directory is made on the disk. (DoomGeneric itself does not write its settings file: that code is disabled upstream.)
- hylibc tests: run inside Hydrogen instead of on the host (`/bin/libctest` at boot, checked by `test-user`). On the host, functions named `malloc` or `printf` would clash with the host C library; running in Hydrogen tests the real code path too.
- DoomGeneric is compiled unmodified with `-w` (third-party warnings are not ours to fix); the platform layer is compiled with `-Wall -Wextra -Werror`.
- Leak check: the kernel buffers a program's ELF image on its heap during `spawn`, and the heap keeps the pages it grew by. After the first DOOM start this showed up as 463 "leaked" frames although the heap byte count was 0. The boot thread now counts the frames the heap took to grow (page tables included) as free: they are reused, and a real heap leak still shows in the heap byte count.
- `test-doom` (9 checks): DOOM button, Freedoom title screen, Enter x4 starts a game (the picture changes), arrows move the player, Escape, Up, Enter, `y` quits with status 0, the window is gone, `/data/.savegame/` made, no leak, no panic.
