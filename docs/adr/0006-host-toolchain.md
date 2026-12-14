# ADR 0006: Host Toolchain and Build Environment

- **Status:** Proposed
- **Date:** 2026-12-14

## Context
H0 requires a pinned, documented toolchain that can build a freestanding x86-64 ELF64 kernel and a UEFI-bootable ISO, boot it in QEMU and attach GDB. The first development host is Windows 11. Linux hosts must remain possible.

## Decision
Cross-compile with LLVM. Clang is natively a cross compiler, so no custom `x86_64-elf` GCC build is needed.

| Role | Tool | Pinned version | Windows source |
|---|---|---|---|
| C compiler | clang | 22.1.8 | MSYS2 `mingw-w64-ucrt-x86_64-clang` |
| Linker | ld.lld | 22.1.8 | MSYS2 `mingw-w64-ucrt-x86_64-lld` |
| ELF inspection | llvm-readelf, llvm-nm, llvm-dwarfdump | 22.1.8 | MSYS2 `mingw-w64-ucrt-x86_64-llvm` |
| Build | GNU make | 4.4.1 | MSYS2 `make` |
| ISO authoring | xorriso | 1.5.6 | MSYS2 `xorriso` |
| Emulator | qemu-system-x86_64 | 11.1.0 | QEMU for Windows installer (`C:\Program Files\qemu`) |
| UEFI firmware | edk2 `edk2-x86_64-code.fd` + `edk2-i386-vars.fd` | shipped with QEMU 11.1.0 | same |
| Debugger | gdb | 17.2 | MSYS2 `mingw-w64-ucrt-x86_64-gdb` |
| Shell | bash | any recent | Git Bash or MSYS2 |

The pins live in `tools/versions.sh` and are enforced by `tools/check-toolchain.sh` (`make toolchain`).

Kernel compilation target: `--target=x86_64-unknown-none-elf`, C17, `-ffreestanding -nostdinc` (only Clang's own freestanding headers), no SSE/x87/MMX, no red zone, `-mcmodel=kernel`, `-O2 -g`, warnings as errors. Link: static, non-PIE, no build ID, `kernel/linker.ld`.

Reproducibility: `-ffile-prefix-map` removes the checkout path from debug info; ISO file and volume dates come from `SOURCE_DATE_EPOCH` (last commit time). `make test-repro` builds twice and requires identical bytes.

## Alternatives considered
- **GCC cross compiler (`x86_64-elf-gcc`).** Must be built from source on every host. Rejected for now; nothing in the kernel depends on Clang-only features, so it can be added later.
- **Building inside WSL.** Works, but splits the toolchain across two operating systems and complicates driving the Windows QEMU and GDB. Kept as a fallback for Linux-only tooling.
- **Docker image.** Good for CI later; heavy for the first milestone.

## Consequences
- A new developer on Windows needs MSYS2 and QEMU for Windows, then `pacman` installs the rest (see `docs/BUILDING.md`).
- QEMU on Windows is a native program: scripts convert paths with `cygpath -m` and keep stdout and stderr of native programs in separate files.
- Updating any pinned tool is a recorded change to this ADR and to `tools/versions.sh`, followed by a full `make test`.

## Reconsider when
CI is introduced (a container image becomes the reference environment), or a needed compiler feature is missing from the pinned version.
