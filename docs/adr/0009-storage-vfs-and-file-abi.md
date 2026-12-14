# ADR 0009: Storage, VFS and File System Calls

- **Status:** Accepted (2026-12-14, with FAT32 instead of the HyFS proposal)
- **Date:** 2026-12-14

## Context
H4 must let user programs list, read and write files through documented interfaces (ROADMAP). This fixes the file system call ABI, the initramfs format, the first writable filesystem (decision 12 in `DECISIONS-NEEDED.md`) and the device path (PCI, VirtIO). Each is an interface that programs or disk images will depend on, so the project rules require an ADR first.

## Decision

### Devices
- **PCI:** enumerate bus 0..255 through the legacy configuration ports 0xCF8/0xCFC. This works on QEMU's default `pc` machine. ECAM (MCFG) is left for when a machine needs it.
- **VirtIO block:** modern VirtIO 1.x over PCI (vendor 0x1AF4, device 0x1042), one split virtqueue, polled completion with interrupts left off. Requests are synchronous: the calling thread waits until the device answers. Interrupt-driven I/O comes with a later scheduler change.
- QEMU runs with `-drive if=none,id=hd,file=build/disk.img,format=raw -device virtio-blk-pci,drive=hd,disable-legacy=on`.

### Initramfs
- Format: POSIX **ustar**, read-only, loaded by Limine as the module `/boot/initramfs.tar`. Files only (no links, no device nodes).
- Built by a project host tool, `tools/mkinitramfs` (C, built with the host compiler), which writes entries in sorted order with mtime set to `SOURCE_DATE_EPOCH`, so the ISO stays reproducible.
- H4 puts the user programs in `/bin` inside it. The kernel starts them from there instead of from separate Limine modules.

### First writable filesystem: FAT32
FAT32 was chosen (2026-12-14) over a project-owned format so that disk images can be read and written by Windows, Linux and macOS, and so that USB sticks prepared on another machine work on real PCs later.

- FAT32 only (FAT12/16 and exFAT are rejected with a log message). 512-byte sectors.
- The volume is either the whole disk (no partition table) or the first MBR partition of type 0x0B or 0x0C.
- Short 8.3 names and VFAT long file names (UCS-2, ASCII subset exposed for now; other characters read as `?`). Created files always get a long name entry plus a generated short name (`NAME~1.EXT` style).
- Supported: read, write, create, truncate, append, seek, mkdir, readdir, unlink of files and of empty directories. Both FAT copies are updated. FSInfo free-cluster hints are updated but not trusted on mount.
- No journal: a crash during a write can leave lost clusters, as with any FAT driver.
- Timestamps: there is no real-time clock driver yet, so new entries get the fixed date 2026-01-01 00:00. This is replaced when an RTC driver exists.
- Disk images are created by a project host tool, `tools/mkfat32` (C), so builds do not depend on mtools or mkfs.fat. The kernel never formats a disk; without a FAT32 volume it logs that and does not mount `/data`.

### VFS
- A mount table maps absolute paths to filesystems: the initramfs at `/`, the FAT32 volume at `/data` when a disk is present.
- The VFS has one operation table per filesystem type: lookup, read, write, readdir, create, mkdir, unlink, truncate. A filesystem that cannot write returns `EROFS`.
- Paths are absolute, components are separated by `/`, `.` and `..` are resolved by the VFS, and the maximum length is 255 bytes (`ENAMETOOLONG`). No working directory yet.
- Open files are reference-counted `struct file` objects (inode, offset, flags) in a per-process table of 16 entries. fds 0, 1 and 2 are the console (fd 0 reads return 0 until there is input, in H5).

### File system calls (extends ADR 0008, same register convention)
| No. | Name | Arguments | Result |
|---|---|---|---|
| 2 | write | fd, buf, len | bytes written. Now also works on file fds. |
| 6 | open | path, flags | fd. Flags: `HY_O_RDONLY 0`, `HY_O_WRONLY 1`, `HY_O_RDWR 2`, `HY_O_CREAT 0x40`, `HY_O_TRUNC 0x200`, `HY_O_APPEND 0x400`. |
| 7 | read | fd, buf, len | bytes read, 0 at end of file |
| 8 | close | fd | 0 |
| 9 | readdir | fd, entry, size | 1 for an entry, 0 at the end. `struct hy_dirent { uint64_t inode; uint32_t type; char name[60]; }` |
| 10 | stat | path, st | 0. `struct hy_stat { uint64_t inode; uint64_t size; uint32_t type; uint32_t links; }` |
| 11 | seek | fd, offset, whence | new offset (whence 0 set, 1 current, 2 end) |
| 12 | mkdir | path | 0 |
| 13 | unlink | path | 0. Removes a file, or a directory only if it is empty. |

`HY_ABI_VERSION` stays 1 because only new calls are added. Existing calls keep their meaning.

## Acceptance (H4)
- Host tests: ustar parsing (valid and corrupted headers), path normalization, FAT32 name conversion, and the FAT32 driver run against an image made by `mkfat32` in a host harness.
- QEMU: the kernel finds the VirtIO disk through PCI and logs its size. A user program lists `/` and `/bin`, reads a file from the initramfs, creates a directory and files on `/data`, writes, reads back, seeks, appends and deletes them.
- Errors: `ENOENT`, `EEXIST`, `ENOTDIR`, `EISDIR`, `EROFS` (writing to the initramfs), `EBADF`, `EFAULT`, `EMFILE` and `ENOSPC` are each produced by a test.
- Persistence: a second boot on the same disk image sees the files written by the first boot.
- No frame or heap leak once the programs exit.

## Consequences
- Disk images are portable: the user can inspect `/data` from the host.
- FAT has no permissions, owners or links. When Hydrogen needs them, a second filesystem comes behind the same VFS without changing the system call ABI.
- The driver is polled: a slow disk stalls the CPU during I/O. This is acceptable on one CPU under QEMU and is revisited with interrupt-driven I/O.
- VirtIO exists only in virtual machines. Real PCs need AHCI or IDE drivers (issue #6).
