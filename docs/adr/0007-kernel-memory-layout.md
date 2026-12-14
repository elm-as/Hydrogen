# ADR 0007: Kernel Virtual Memory Layout and Early Memory Management

- **Status:** Proposed
- **Date:** 2026-12-14

## Context
H2 replaces the bootloader's page tables with the kernel's own, adds a physical page allocator and a kernel heap. Choices about address ranges are hard to change once user space (H3) exists.

## Decision

### Paging
Four-level paging (48-bit virtual addresses). Five-level paging is out of scope. `EFER.NXE` and `CR0.WP` are enabled; every mapping has the least permissions it needs.

### Virtual layout
| Range | Size | Use |
|---|---|---|
| `0x0000000000000000` - `0x00007fffffffffff` | 128 TiB | User space (H3). Page 0 is never mapped. |
| `0xffff800000000000` + physical address | up to 64 TiB | Direct map of physical memory (HHDM). The offset is the one Limine reported; the kernel keeps it so that pointers obtained during boot stay valid. Mapped read/write, no-execute. Only memory-map regions are mapped, not holes. |
| `0xffffc00000000000` - `0xffffc0ffffffffff` | 1 TiB | Kernel heap, grows upward on demand. |
| `0xffffd00000000000` - `0xffffd0ffffffffff` | 1 TiB | Kernel stacks, each followed by an unmapped guard page below it. |
| `0xffffe00000000000` - `0xffffe0ffffffffff` | 1 TiB | MMIO mappings (local APIC, later PCI BARs), uncached. |
| `0xffffffff80000000` - top | 2 GiB | Kernel image: `.text` R+X, `.rodata` R, `.data`/`.bss` R+W, NX where not code. |

The upper half (PML4 entries 256 to 511) is shared by every address space; H3 copies those entries into each user PML4.

### Physical memory
A bitmap allocator over the usable regions of the memory map, one bit per 4 KiB frame. Frame 0 and everything below 1 MiB are never handed out (firmware and real-mode leftovers). Bootloader-reclaimable memory is not reused yet: it still holds the Limine-provided stack and data until the kernel no longer needs them.

### Kernel heap
`kmalloc`/`kfree` with a first-fit free list in the heap range, 16-byte alignment, headers with a magic value to detect double frees and overruns, pages mapped on demand. Simplicity over speed until profiling says otherwise.

### Interrupts and timer
GDT with kernel code/data, user code/data (for H3) and a TSS whose IST1 stack is used by the double-fault handler. IDT with all 32 exception vectors. The legacy 8259 PICs are remapped and masked; the local APIC (xAPIC mode, mapped in the MMIO range) delivers a periodic timer at 100 Hz, calibrated against PIT channel 2.

## Alternatives considered
- **Keep Limine's page tables.** Simpler, but the kernel would not control permissions or know its own mappings, and H3 needs per-process tables anyway.
- **Buddy allocator for physical memory.** Better for contiguous multi-page allocations; not needed before DMA buffers grow beyond a few pages. Revisit with VirtIO (H4) if needed.
- **x2APIC.** QEMU supports it, but xAPIC works on more hardware and is enough for one CPU.

## Consequences
- The kernel must never assume that memory outside the memory map is reachable through the HHDM.
- Heap and stack ranges are fixed by this ADR; growing past 1 TiB requires a new decision.
- Single CPU only. SMP will need per-CPU GDT/TSS and APIC setup.
