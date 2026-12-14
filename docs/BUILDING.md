# Building and Running Hydrogen

## 1. Host setup

### Windows (reference host)
1. Install [MSYS2](https://www.msys2.org) in `C:\msys64`.
2. Install QEMU for Windows in `C:\Program Files\qemu` (version 11.1.0; it ships the edk2 UEFI firmware).
3. In an MSYS2 shell, install the toolchain:
   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-clang mingw-w64-ucrt-x86_64-lld \
       mingw-w64-ucrt-x86_64-llvm mingw-w64-ucrt-x86_64-gdb xorriso make dosfstools
   ```
4. Build from **cmd or PowerShell with `hmake.cmd`** (for example `.\hmake test`), or from an **MSYS2 UCRT64** shell with `make`. Other install locations can be given with `HYDROGEN_MSYS2_ROOT` and `HYDROGEN_QEMU_DIR`.

**Do not use Git Bash.** It ships its own MSYS runtime (3.6.9 here, MSYS2 has 3.6.10). Running MSYS2's `make`, `cp` or `xorriso` from it mixes the two runtimes, and on 2026-12-14 this made test runs hang for 2 to 8 minutes at random. `tools/env.sh` now refuses that shell.

### Linux
Install clang, lld, llvm, make, xorriso, qemu-system-x86 and OVMF from the distribution, ideally at the versions pinned in `tools/versions.sh`. If the firmware is somewhere unusual, set `HYDROGEN_OVMF_CODE` and `HYDROGEN_OVMF_VARS`.

### Check
```bat
hmake toolchain
```
Any version that differs from the pins fails the check. `HYDROGEN_ALLOW_TOOL_MISMATCH=1` turns failures into warnings, for experiments only.

## 2. Build
```bat
hmake           :: build/hydrogen.elf and build/hydrogen.iso
```
(In an MSYS2 UCRT64 shell or on Linux: `make`. The examples below write `make`; on Windows from cmd/PowerShell, use `hmake` instead.)
The first build downloads Limine 12.11.3 into `build/deps/` and checks its SHA-256. All outputs stay under `build/`.

## 3. Run
| Command | Effect |
|---|---|
| `make run` | QEMU window, serial output on the terminal |
| `make run-headless` | no window, serial output only (stop with Ctrl+C) |
| `make debug` | CPU paused at power-on, GDB stub on `tcp::1234` |

QEMU uses a q35 machine, 256 MiB of RAM and a fresh copy of the UEFI variable store on each run.

## 4. Debug with GDB
In one terminal:
```sh
make debug
```
In another:
```sh
gdb build/hydrogen.elf -ex "target remote tcp:127.0.0.1:1234" -ex "hbreak kmain" -ex "continue"
```
Use `hbreak` (hardware breakpoint): the kernel is not mapped yet when GDB attaches, so a software breakpoint cannot be written into it. On Windows, use the `tcp:` prefix; the MinGW GDB misreads a bare `host:port`.

## 5. Tests
```sh
make test
```
See `docs/TESTING.md` for what each test checks and the last recorded results.

## 6. Cleaning
- `make clean` removes build outputs and keeps downloaded dependencies.
- `make distclean` removes the whole `build/` directory.
