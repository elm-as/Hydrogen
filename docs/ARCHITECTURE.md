# Hydrogen Architecture

**Status:** Initial proposal — subject to ADR review  
**Target:** x86-64 / UEFI  
**Bootloader:** Limine  
**Executable format:** ELF64

## 1. Architectural goals
Hydrogen is an independent operating system. It must boot on virtual or physical x86-64 hardware without relying on another operating-system kernel.

Priorities:
1. Correctness and debuggability.
2. Clear subsystem boundaries.
3. Memory and process isolation.
4. Incremental hardware support.
5. A native graphical environment.
6. A project-owned programming language and compiler.
7. Long-term self-hosting.

## 2. Initial architecture decision
The initial kernel architecture is a **modular monolithic kernel**. Core mechanisms execute in Ring 0. User applications and, where practical, higher-level services execute in Ring 3.

This is a provisional decision. The project must record the rationale and alternatives in `docs/adr/0001-kernel-architecture.md` before implementation becomes difficult to reverse.

## 3. Layer model
- Firmware: UEFI.
- Bootloader: Limine, initially.
- Kernel entry and architecture layer: x86-64-specific startup, CPU tables, interrupt entry, context switching.
- Generic kernel: memory management, scheduler, process model, syscall dispatch, synchronization.
- Drivers: initially QEMU-oriented devices such as VirtIO block and emulated input.
- User space: init, shell, runtime, libraries and applications.
- Graphics: framebuffer, software renderer, compositor and window server.
- Developer tools: Hydrogen Language compiler, debugger and build tools.

## 4. Boot contract
The bootloader loads an ELF64 kernel and passes boot information. The kernel must validate all boot information before using it. Required information includes the memory map, framebuffer details when available, and module information where used.

The kernel must not assume that firmware services remain available after the boot handoff unless explicitly specified by the boot protocol.

## 5. CPU privilege and memory
- Ring 0 is reserved for kernel execution.
- User applications run in Ring 3.
- User address spaces must not map kernel memory as user-accessible.
- Use page permissions and NX where supported.
- Define and document kernel virtual address layout before enabling complex allocation.
- The initial implementation may use four-level paging; five-level paging is out of scope until required.

## 6. Processes and scheduling
The intended model includes processes, threads, preemptive scheduling, context switching and a documented syscall ABI. Begin with the smallest correct single-core implementation. SMP is deferred.

## 7. Storage
Use an initramfs for early user-space files. Add VirtIO block support and a VFS before developing HydrogenFS. FAT32 may be used as an interoperability filesystem. A proprietary filesystem is not a prerequisite for running applications.

## 8. Graphics
Start with the boot-provided framebuffer and software rendering. Keep graphics APIs independent of the specific framebuffer implementation. Introduce a user-space compositor/window server only when process, memory and IPC foundations are sufficiently stable.

## 9. Language and compiler
Hydrogen Language is project-owned. Its syntax, semantics, type system, module model, calling convention and standard library must be specified before the compiler is considered stable. LLVM is an acceptable initial backend; it does not replace the project-owned frontend.

## 10. DOOM integration target
Use DoomGeneric as the first porting target after user-space execution, filesystem access, timer and input are operational. Treat Chocolate Doom as a later, more demanding compatibility exercise. Use legally distributable game data such as Freedoom.

## 11. Host versus target separation
Host tools run on the developer's existing operating system. Target components run on Hydrogen. Build scripts and cross-compilers may use the host environment; the resulting kernel and user programs must not depend on the host kernel at runtime.
