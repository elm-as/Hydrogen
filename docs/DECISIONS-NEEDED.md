# Decisions Required Before or During Implementation

These items are intentionally not silently fixed by the initial specification.

1. **Kernel architecture:** approve or revise the proposed modular monolithic design.
2. **Boot protocol:** proposed in ADR 0002 (Limine 12.11.3, base revision 6, UEFI only). Awaiting approval.
3. **Toolchain:** proposed in ADR 0006 (Clang/LLD 22.1.8, GNU make 4.4.1, xorriso 1.5.6, QEMU 11.1.0, GDB 17.2). Awaiting approval.
4. **Kernel virtual layout:** document canonical address ranges and direct-map policy.
5. **Interrupt controller:** define the initial QEMU APIC configuration.
6. **Scheduler:** resolved by ADR 0008 (round-robin, 10 ms slice, no priorities yet).
7. **Syscall ABI:** resolved by ADR 0008.
8. **User ABI:** resolved by ADR 0008 (static ELF64, W^X, no TLS yet).
9. **Graphics API:** define pixel formats, surface ownership and event delivery.
10. **Language design:** approve syntax, types, memory model, modules and error handling before stabilizing the compiler.
11. **LLVM licensing/version:** record the chosen distribution and its implications.
12. **Filesystem:** resolved by ADR 0009 (FAT32, read/write, behind a VFS).
13. **Audio:** select an emulated QEMU device only when audio work begins.
14. **Project license:** choose a license after reviewing all third-party components.

Each decision affecting architecture must be recorded as an ADR.
