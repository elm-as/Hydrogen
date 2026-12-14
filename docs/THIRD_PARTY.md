# Third-Party Components

Every external component, its version, license and role. Nothing listed here is linked into the Hydrogen kernel unless the "Role" column says so.

| Component | Version | License | Where | Role |
|---|---|---|---|---|
| Limine bootloader (binary release) | 12.11.3 | BSD-2-Clause (see `LICENSE` in the archive; its own third-party notices in `3RDPARTY.md`) | Downloaded by `tools/fetch-limine.sh` into `build/deps/`, SHA-256 pinned in `tools/versions.sh`. Not stored in the repository. | UEFI bootloader. `BOOTX64.EFI`, `limine-uefi-cd.bin` and `LICENSE` are copied into the ISO. Runs before the kernel and hands over control; not part of the kernel. |
| Limine boot protocol header `limine.h` | limine-protocol commit `877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157` (2026-11-14) | 0BSD | `third_party/limine-protocol/limine.h` (unmodified copy) | Compiled into the kernel: request/response structure definitions only, no code. |
| font8x8 (`font8x8_basic.h`) | commit `8e279d2d` | Public Domain | `third_party/font8x8/` (unmodified copy) | Compiled into the kernel: 8x8 glyph bitmaps for the framebuffer console. Data only. |
| edk2 / OVMF firmware | shipped with QEMU 11.1.0 | BSD-2-Clause-Patent and others (see QEMU's `share/edk2-licenses.txt`) | Host only, from the QEMU installation | Emulated UEFI firmware for testing. Not distributed by Hydrogen. |
| LLVM (clang, lld, tools) | 22.1.8 | Apache-2.0 WITH LLVM-exception | Host only | Cross compiler and linker. Clang's freestanding headers (`stdint.h`, `stddef.h`, `stdbool.h`) are used by the kernel. |
| GNU make, xorriso, GDB | see ADR 0006 | GPL | Host only | Build, ISO authoring, debugging. Not distributed. |
| dosfstools (`mkfs.fat`, `fsck.fat`) | 4.2 | GPL-3.0 | Host only, tests | Independent FAT32 reference: formats a test image and checks images written by the Hydrogen driver. Not distributed. |

## Notes
- The Limine release archive also has a detached signature (`limine-binary.tar.gz.sig`). It is not verified yet; the SHA-256 pin was recorded from the official GitHub release on 2026-12-14. Verifying the signature against the maintainer's key is open work.
- No Linux or BSD kernel, and no part of one, is used or shipped. `tools/check-iso.sh` fails if the ISO holds any file beyond the expected five.
