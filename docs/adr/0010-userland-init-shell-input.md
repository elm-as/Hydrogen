# ADR 0010: Userland: init, Program Launch, Console Input and Shell

- **Status:** Accepted (2026-12-14, with AZERTY as the default layout)
- **Date:** 2026-12-14

## Context
H5 asks that Hydrogen boot into its own user space and launch independent programs (ROADMAP). Today the kernel starts every program listed in `/etc/boot.list` and waits for all of them. A shell needs three things the ABI lacks: starting a program from user space, waiting for it, and reading keyboard input. These extend ADR 0008 and ADR 0009, so the project rules require an ADR first.

## Decision

### init
- The kernel starts exactly one program, `/bin/init` (pid 1). The kernel panics if init cannot start, and also if init exits.
- init waits 50 ms, then reads `/etc/boot.list`, starts each program in it, waits for all of them and logs their exit statuses. The H3 and H4 tests keep working unchanged. Then init starts `/bin/sh` on the console and restarts it, 100 ms after it exits. While only init exists, the kernel compares memory use with the first such moment and logs any leak; the first comparison prints `HYDROGEN_BOOT_OK`.
- Process creation and exit messages go to the serial log only, so the screen shows the shell session.
- The kernel command-line option `hydrogen.init=<path>` overrides `/bin/init` for tests.

### New system calls (ABI version stays 1, numbers are appended)
| No. | Name | Arguments | Result |
|---|---|---|---|
| 14 | spawn | path, argv (NULL-terminated array of strings) | pid of the new process |
| 15 | wait | pid (or -1 for any child), status pointer | pid of the child that exited |
| 16 | getppid | none | parent pid (0 for init) |

- `spawn` loads a static ELF from the VFS (ADR 0008 rules). It copies at most 32 arguments and 4 KiB of argument text onto the new stack, as `argc` / `argv` / NULL `envp`, following the ADR 0008 layout. The child inherits nothing else: it gets fds 0, 1 and 2 on the console. No `fork`/`exec` pair: `spawn` is simpler to get right without copy-on-write.
- `wait` blocks until a child exits and returns `-HY_ECHILD` (new error code 10) if there are no children. A child that exits before its parent waits stays a zombie, holding only its pid and status. Orphans are re-parented to init, which reaps them.
- `exit` now wakes a parent blocked in `wait`.

### Console input
- PS/2 keyboard on IRQ 1, routed through the I/O APIC (found through the ACPI MADT; the MADT parser lives in the kernel). Scan code set 1. French AZERTY is the default layout (with AltGr for `~ # { [ | ` \ ^ @ ] }`); `hydrogen.kbd=us` selects US QWERTY. The console font is ASCII only, so é, è, ç, à and ù type their base letter for now.
- A kernel line discipline turns keys into bytes: echo, backspace and Enter. `read(0, ...)` blocks until a full line is available and returns it with its `\n`. Ctrl+C and raw mode are left for later.
- QEMU tests type through the QEMU monitor (`sendkey`), translated for AZERTY, and check the output on serial. Serial input is not implemented in H5.

### Shell (`/bin/sh`, project-owned)
- Builtins: `help`, `exit`, `echo`. No `cd`: there is no working directory yet, so paths are absolute.
- Programs: `ls`, `cat`, `mkdir`, `rm`, `write` (write its arguments to a file) and `uname`. No `ps` yet. A command `name args...` runs `/bin/name` through `spawn` and `wait`, then prints the exit status when it is non-zero.
- No pipes or redirection in H5.

## Acceptance (H5)
- The kernel starts only `/bin/init`. init runs the `/etc/boot.list` programs (H3 and H4 tests still pass), then the boot reaches the `hydrogen$` prompt.
- Typed on the PS/2 keyboard, `ls /bin`, `cat /etc/motd`, `mkdir /data/x`, `write /data/x/f hello`, `cat /data/x/f`, `rm /data/x/f` and `rm /data/x` all produce the expected output.
- An unknown command prints `sh: not found`, and a program that faults is reported by the shell while the shell keeps running.
- `wait` returns the right status. ECHILD is tested. Zombies and orphans are reaped, and there is no frame or heap leak after 50 spawn/exit cycles.
- A PS/2 keypress injected through the QEMU monitor reaches the shell.

## Consequences
- Process creation stays simple and copy-free. Programs that need `fork` semantics will not get them.
- Without a working directory every path is absolute. That may be added later without changing these calls.
- The kernel gains its first ACPI table parser (MADT). Real machines from the dual-core era have one, so this also helps issue #6.
