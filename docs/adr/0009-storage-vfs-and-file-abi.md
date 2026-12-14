# ADR 0009: Storage, VFS and File System Calls

- **Status:** Proposed
- **Date:** 2026-12-14

## Context
H4 must let user programs list, read and write files through documented interfaces (ROADMAP). This fixes the file system call ABI, the initramfs format, the on-disk format of the first writable filesystem (decision 12 in `DECISIONS-NEEDED.md`) and the device path (PCI, VirtIO). Each is an interface that programs or disk images will depend on, so AGENTS.md requires an ADR first.

## Decision

### Devices
- **PCI:** enumerate bus 0..255 through the legacy configuration ports 0xCF8/0xCFC. This works on QEMU's default `pc` machine. ECAM (MCFG) is left for when a machine needs it.
- **VirtIO block:** modern VirtIO 1.x over PCI (vendor 0x1AF4, device 0x1042), one split virtqueue, polled completion with interrupts left off. Requests are synchronous: the calling thread waits until the device answers. Interrupt-driven I/O comes with a later scheduler change.
- QEMU runs with `-drive if=none,id=hd,file=build/disk.img,format=raw -device virtio-blk-pci,drive=hd,disable-legacy=on`.

### Initramfs
- Format: POSIX **ustar**, read-only, loaded by Limine as the module `/boot/initramfs.tar`. Files only (no links, no device nodes).
- Built by a project host tool, `tools/mkinitramfs` (C, built with the host compiler), which writes entries in sorted order with mtime set to `SOURCE_DATE_EPOCH`, so the ISO stays reproducible.
- H4 puts the user programs in `/bin` inside it. The kernel starts them from there instead of from separate Limine modules.

### First writable filesystem: HyFS v1 (project-owned)
FAT32 was considered for its host tooling, but its long-name and cluster-chain rules make a large first driver. ext2 has the same problem. HyFS v1 is small enough to implement and test completely in H4:

- 4096-byte blocks. Block 0 is the superblock (magic `"HYFS0001"`, block count, inode count, offsets of the other areas). Then the block bitmap, then the inode table, then data.
- An inode (128 bytes) has a type (file or directory), size, link count, 12 direct block pointers and 1 single-indirect pointer. The maximum file size is (12 + 512) x 4 KiB = 2 MiB, which is enough for H4.
- A directory is a file of 64-byte entries (inode number, then a 60-byte NUL-padded name). Names are at most 59 bytes and may not contain `/` or NUL.
- No journal. Writes go straight to the disk. A crash may leave the filesystem inconsistent; `fsck` is left for later.
- Disks are created by a host tool, `tools/mkhyfs`. If the kernel finds no HyFS superblock it reports it and does not mount the disk. It never formats a disk by itself.

### VFS
- A mount table maps absolute paths to filesystems: the initramfs at `/`, HyFS at `/data` when a disk is present.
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
- Host tests: ustar parsing (valid and corrupted headers), HyFS image creation by `mkhyfs`, path normalization.
- QEMU: the kernel finds the VirtIO disk through PCI and logs its size. A user program lists `/` and `/bin`, reads a file from the initramfs, creates a directory and files on `/data`, writes, reads back, seeks, appends and deletes them.
- Errors: `ENOENT`, `EEXIST`, `ENOTDIR`, `EISDIR`, `EROFS` (writing to the initramfs), `EBADF`, `EFAULT`, `EMFILE` and `ENOSPC` are each produced by a test.
- Persistence: a second boot on the same disk image sees the files written by the first boot.
- No frame or heap leak once the programs exit.

## Consequences
- Hydrogen owns its first disk format. It needs host tools to create images and is not readable by other systems.
- The driver is polled: a slow disk stalls the CPU during I/O. This is acceptable on one CPU under QEMU and is revisited with interrupt-driven I/O.
- Choosing FAT32 or ext2 later would mean a new filesystem driver behind the same VFS, without changing the system call ABI.
