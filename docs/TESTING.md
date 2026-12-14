# Hydrogen Testing Strategy

## 1. Principles
A successful compilation is not proof of correctness. Every milestone must have observable acceptance criteria and reproducible test commands.

## 2. Test layers
### Host-side tests
Use host-executable tests for pure algorithms where practical:
- Parsers and format readers.
- Data structures.
- Compiler frontend.
- Filesystem metadata logic.
- Utility functions that do not depend on privileged instructions.

Host tests must not be confused with target-kernel tests.

### Build tests
- Clean build from a fresh checkout.
- Verify expected ELF format and architecture.
- Verify linker sections and symbols.
- Verify ISO contents.
- Treat warnings as errors where practical, with documented exceptions.

### QEMU integration tests
- UEFI boot.
- Serial boot markers.
- Exception handling.
- Memory allocation.
- Interrupt/timer behavior.
- User-mode transition.
- Syscalls.
- ELF loading.
- Filesystem operations.
- Input and graphics.
- Application launch and exit.

### Regression tests
Every fixed bug should, where feasible, gain a regression test. Preserve a known-good boot smoke test throughout development.

## 3. Debugging
Development builds should retain symbols. Provide a QEMU debug target that pauses the guest and exposes a GDB connection. Keep serial logging available even after graphical output exists.

## 4. Test result reporting
For each run, record:
- Exact command.
- Tool versions.
- Exit status.
- Relevant output.
- Pass/fail result.
- Known environmental limitations.

Never report a test as passed if it was not executed or if its result is ambiguous.

## 5. H0 test targets
| Target | Script | What it proves |
|---|---|---|
| `make toolchain` | `tools/check-toolchain.sh` | Every host tool is present at its pinned version; UEFI firmware found. |
| `make test-static` | `tools/check-kernel.sh`, `tools/check-iso.sh` | Kernel is a static ELF64 x86-64 executable, entry `kmain` at or above `0xffffffff80000000`, Limine request section and debug info present, no W+X segment. ISO holds exactly the five expected files and a UEFI El Torito image. |
| `make test-boot` | `tools/test-boot.sh` | QEMU (q35, edk2) boots the ISO through Limine and the kernel prints `HYDROGEN_BOOT_OK` on COM1. Fails on `HYDROGEN_BOOT_FAILED`, early QEMU exit or timeout. |
| `make test-host` | `tests/host/test_lib.c` | Host-compiled unit tests for `lib/format.c` (printf engine: widths, flags, INT64_MIN, truncation, invalid specifiers) and `lib/cmdline.c` (whole-word keys, values). Also runs `test_gfx` (35 pixel checks of `libgfx`: clipping, blending, rounded rectangles, lines, discs, rings, gradients, blits, text, clip rectangles). |
| `make test-fb` | `tools/test-fb.sh` | QEMU screendump after boot: the kernel's banner bar, console text and background colours are on screen. |
| `make test-panic` | `tools/test-panic.sh` | Kernels booted with `hydrogen.test=<case>` print `HYDROGEN_PANIC`, the expected message, `file:line`, a backtrace, and never reach `HYDROGEN_BOOT_OK`. Cases: `panic`, `assert` (H1); `pagefault` (unmapped write), `divzero`, `ud`, `nx` (jump into `.bss`), `wp` (write to `.rodata`), `stackoverflow` (guard page hit, double fault handled on the IST stack), `doublefree` (heap) (H2). |
| `make test-user` | `tools/test-user.sh` | H3: the boot runs ping, pong, spin, two isolate and badptr in ring 3. Checks interleaved output, preemption of a program that makes no system call, separate address spaces at the same virtual address, `EFAULT`/`EBADF`/`ENOSYS`, the kill of a process that reads kernel memory (status 142), exit statuses, and zero leaked frames or heap bytes once all programs are reaped. `make test-host` also runs `test_elf` (30 checks of the ELF validator, including 23 corrupted headers, plus the real user executables). |
| `make test-fs` | `tools/test-fs.sh` | H4: two boots on one fresh FAT32 image made by `mkfat32`. Checks the PCI scan, the VirtIO disk size, both mounts, `ls`, reads from the initramfs, every error code fstest can reach, writes, seeks, appends and deletes on `/data`, a boot counter that survives the reboot, no leak, then `fsck.fat` (dosfstools) on the image. `make test-host` also runs `test_fs` (265 checks: paths, ustar parsing with corrupted archives, the FAT32 driver on a `mkfat32` image and a `mkfs.fat` image, ENOSPC) and `fsck.fat` on both images afterwards. |
| `make test-shell` | `tools/test-shell.sh` | H5: types a whole session on the PS/2 keyboard through QEMU `sendkey`, translated for AZERTY: help, a typo fixed with Backspace, every AZERTY letter, digit and punctuation used, `ls`, `cat`, `mkdir`, `write`, `rm` on `/data`, an unknown command, a faulting program, an exit status, `exit` (init restarts the shell) and the kernel leak check after the session. Leaves a screenshot in `build/hydrogen-shell.ppm`. The boot list also runs `spawntest` (50 spawn/wait cycles, argv, getppid, ECHILD, an orphan collected by init). |
| `make test-gui` | `tools/test-gui.sh` | H6: types `gui`, then drives the desktop with QEMU `mouse_move`, `mouse_button` and `sendkey`: opens the terminal from the bar, runs `ls /bin` in it, drags it by its title bar, focuses the clock with a click, closes the terminal with its button, draws a stroke in `paint` and saves it to `/data`, opens the Apollo 17 photo in `viewer` (two pixels compared with the `.himg` file), leaves with Ctrl+Alt+Backspace and exits the shell. Checks 18 items, most on screenshot pixels (`build/hydrogen-gui-*.ppm`), plus the kernel leak check after the session. |
| `make test-lang` | `tools/test-lang.sh` | H7: types `hy` commands on the AZERTY keyboard and checks the output of the examples (bonjour, factorielle, fizzbuzz in order, tri, the guessing game fed three lines through `lire()`), a compile error in French with line and column and exit status 1, a runtime error after the output that came before it, a missing file, and the leak check after the session (17 checks). `make test-host` also runs `test_lang`: 48 small programs covering every statement, operator, built-in and error message, then the seven examples against `tests/lang/*.out` and `*.err`. |
| `make test-edit` | `tools/test-edit.sh` | Editor: opens it from the desktop bar, checks keyword colors and line numbers on the screenshot, changes the template loop with the arrows, End and Backspace, runs it with Ctrl+R (5 output lines and the end line in the output pane), breaks a line and runs again (status 1), then from the text shell reads the saved file and runs it with `hy` (same error, line 7 column 30), and checks for leaks (8 checks). |
| boot self-tests | `kernel/src/ktest.c` | Run on every boot, so `test-boot` covers them: 512-frame allocation (alignment, zeroing, no frame handed out twice, counts restored), contiguous run; page map/translate/unmap, aliasing through the direct map, `.text` R+X / `.rodata` R+NX / `.data` RW+NX, page 0 unmapped; 200 heap blocks with overlap detection, interleaved frees, merge check, 256 KiB block, leak check; 200 ms timer sleep = 20 ticks at 100 Hz. Any failure panics. |
| `make test-gdb` | `tools/test-gdb.sh` | QEMU starts paused (CPU on the reset vector, no kernel output), GDB attaches, a hardware breakpoint stops in `kmain` before the kernel prints its marker. |
| `make test-negative` | `tools/test-negative.sh` | The harness can fail: wrong marker, ISO without kernel, ISO content check and ELF check on wrong inputs must all report FAIL. |
| `make test-repro` | `tools/test-repro.sh` | Two independent builds produce byte-identical `hydrogen.elf` and `hydrogen.iso`. |
| `make test` | all of the above | Full H0 gate. |

## 6. H0 acceptance checklist
- [x] Toolchain versions documented and pinned (ADR 0006, `tools/versions.sh`).
- [x] Clean build succeeds (`make distclean && make test`).
- [x] Kernel artifact is ELF64 x86-64.
- [x] Limine configuration is validated (boot test reaches the kernel with base revision 6).
- [x] ISO is generated reproducibly.
- [x] QEMU boots through UEFI.
- [x] Serial output is captured.
- [x] GDB can attach to paused QEMU.
- [x] Build and run instructions are documented (`docs/BUILDING.md`).
- [ ] ADR 0002 and ADR 0006 approved by the maintainer.

## 7. Recorded results
### 2026-12-14, Windows 11 Pro (build 26300), MSYS2 UCRT64 via `hmake.cmd`
Command (PowerShell): `hmake distclean`, then `hmake test` twice. Exit status 0 both times (144 s and 126 s).

Tools: clang/ld.lld/llvm 22.1.8 (MSYS2 UCRT64), GNU make 4.4.1, xorriso 1.5.6, QEMU 11.1.0 (v11.1.0-12130-ge470268ff4) with its bundled edk2, GDB 17.2, Limine 12.11.3.

| Target | Run 1 | Run 2 | Notes |
|---|---|---|---|
| toolchain | PASS | PASS | all pins matched |
| test-static | PASS | PASS | 10/10 ELF checks; ISO 5 files + UEFI image |
| test-boot | PASS (15 s) | PASS (11 s) | first serial byte after 9 to 11 s: firmware start-up |
| test-gdb | PASS | PASS | stopped at `kmain + 4` |
| test-negative | PASS | PASS | 4/4 failure cases detected |
| test-repro | PASS | PASS | ELF and ISO byte-identical across two builds |

Serial output of a successful boot (Limine's cursor escape codes removed):
```
BdsDxe: starting Boot0001 "UEFI QEMU DVD-ROM QM00005 " ...
limine: Loading executable `boot():/boot/hydrogen.elf`...
limine: Base revision:   6
Hydrogen 0.0.0-h0 (x86-64, UEFI, Limine)
[boot] kernel entry reached, kmain at 0xffffffff80001360
[boot] Limine base revision 6 accepted
[boot] HYDROGEN_BOOT_OK
[boot] nothing else to do yet, halting
```

### Failure found and fixed the same day
Earlier runs from Git Bash failed intermittently: one boot test saw no serial output in 120 s and runs took up to 699 s. Cause: Git Bash (MSYS runtime 3.6.9) running MSYS2 tools (runtime 3.6.10), which mixed the two runtimes and stalled process creation for minutes. Fix: `hmake.cmd` launches MSYS2 bash from a native process, and `tools/env.sh` refuses Git Bash. Also fixed: killing the shell pid did not always stop the native QEMU, so test scripts now stop QEMU by the pid it writes with `-pidfile` and check that it is gone.

Known limitations:
- Limine's serial output uses terminal cursor-positioning sequences, which make raw logs noisy.
- Only QEMU has been tested. No physical hardware yet.

### H3 (2026-12-14)

`hmake.cmd test`: rc=0 in 379 s. Host tests 34/0 and ELF tests 30/0; check-kernel, check-iso (10 files), test-boot (~17 s), test-fb, test-panic 9/9, test-user 13/13, test-gdb, test-negative 4/4 and test-repro all PASS.
The first test-user run failed: a kernel `kprintf` was preempted mid-line and pong's output landed inside it. `kputs`/`kprintf` now run with interrupts disabled.

### H4 (2026-12-14)

`hmake.cmd test`: rc=0 in 550 s. Host tests 34/0, ELF tests 31/0, fs tests 265/0 with `fsck.fat` PASS on both images; test-user 13/13; test-fs 18/18; every H0 to H3 target PASS.
Bugs found by the tests on the way: a heap overflow in the test program itself (buffer smaller than the read), and a missing volume label entry in `mkfat32` images reported by `fsck.fat`.

### H5 (2026-12-14)

`hmake.cmd test`: rc=0 in 651 s. Host 34/0, ELF 41/0 (16 real executables), fs 265/0 with `fsck.fat` PASS on both images; test-user, test-fs, test-shell (16 checks) and every earlier target PASS.
Found on the way: the backspace step of test-shell first sent the US key `a`, which is `q` on AZERTY; the test was wrong, not the driver. A first version of the kmain change was applied twice by a bad text replacement; the file was restored from git and the change redone.

### H6 (2026-12-14)

`hmake.cmd test`: rc=0 in 585 s. Host 34/0, gfx 32/0, ELF 44/0 (19 real executables), fs 265/0 with `fsck.fat` PASS on both images; test-gui (14 checks) and every earlier target PASS.
Found on the way: the PS/2 mouse did not answer at first because the keyboard interrupt handler read its replies (the setup now runs with interrupts off, then drains the controller); the first test-gui run read the screenshots one byte off (the PPM header is 16 bytes, not 15).

### H6, second step (2026-12-14)

`hmake.cmd test`: rc=0 in 598 s. Host 34/0, gfx 35/0, ELF 46/0 (21 real executables), fs 265/0 with `fsck.fat` PASS on both images; test-gui (18 checks, now with paint and viewer) and every earlier target PASS. test-gui ran once more alone after the clock was made to draw off screen: PASS.
Found on the way: with partial redraws, a window that lost the focus kept its focused title color when a new window opened (the old top window was not marked for redraw); the first paint check looked at a pixel off the stroke.

### H7 (2026-12-14)

`hmake.cmd test`: rc=0 in 861 s. Host 34/0, gfx 35/0, lang 55/0 (48 programs plus the 7 examples), ELF and fs as before; test-lang (17 checks) and every earlier target PASS.
Then the Makefile was changed so that a new version number rebuilds the objects that embed it (the first H7 screenshot still showed 0.6.0-h6). After that change: test-lang, test-repro and test-boot PASS.
Found on the way: one expected column in test_lang was wrong (the test, not the compiler).

### Editor (2026-12-14)

`hmake.cmd test`: rc=0 in 795 s, test-edit (8 checks) and every earlier target PASS.
Found on the way: two mistakes in the test itself (the bar button position, and the expected error position, which is line 7 column 30).

### H8: DOOM (2026-12-14)

| Target | Script | What it checks |
|---|---|---|
| `make test-doom` | `tools/test-doom.sh` | DOOM from the desktop bar: Freedoom title screen, Enter x4 starts a game (picture changes), arrows move the player, quit through the menu (status 0), window gone, `/data/.savegame/` made, no leak, no panic (9 checks). |

`test-user` also checks `fputest` (FPU/SSE state kept across preemption, two rounding modes, exact sums) and `libctest` (33 hylibc checks).

Full suite `hmake.cmd test`: rc=0 in 842 s, every target PASS. That run did not include `test-doom` yet (it was missing from the `test` list; added after). Then, on version 0.8.0-h8: `test-doom`, `test-boot` and `test-repro` PASS.
Found on the way: the leak check counted kernel heap growth as a leak (fixed, see ADR 0013); DoomGeneric does not save its settings (upstream code disabled), so the test checks the save directory instead.

### H9: sound (2026-12-14)

| Target | Script | What it checks |
|---|---|---|
| `make test-audio` | `tools/test-audio.sh` | QEMU records the AC'97 output to a WAV while `musique` plays: AC'97 found, first note 515-531 Hz, 11 notes, 5-7 s of sound, no leak (6 checks). |

`test-doom` now also records a WAV and checks that DOOM's sound effects are on and audible (11 checks).

Full suite `hmake.cmd test`: rc=0 in 1467 s, every target PASS (test-doom and test-audio included).
