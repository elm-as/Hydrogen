# Hydrogen Development Roadmap

Milestones are acceptance-gated, not calendar-gated. Do not start a later milestone merely because the previous code compiles.

## H0 — Foundation
Deliver:
- Repository conventions and documentation.
- Pinned and documented toolchain.
- Cross-compilation environment.
- Limine integration.
- QEMU and UEFI firmware configuration.
- Reproducible ISO build.
- Serial output and GDB launch configuration.
- Basic automated build/boot smoke test.

Acceptance:
- A clean checkout can build the ISO using documented commands.
- QEMU starts the image through UEFI.
- The boot path is observable through serial output.
- GDB can attach to a paused QEMU instance.
- No Linux/BSD kernel is included or required.

## H1 — First boot
- Kernel entry.
- Validate bootloader information.
- Serial logging.
- Framebuffer discovery and basic text/pixel output.
- Panic and assertion facilities.

Acceptance: Hydrogen kernel boots in QEMU, emits a recognizable boot banner and reports failures usefully.

## H2 — Kernel core
- GDT and IDT.
- CPU exception handlers.
- Interrupt controller and timer.
- Physical page allocator.
- Virtual memory and page permissions.
- Kernel heap.

Acceptance: exception tests and memory allocation tests pass; invalid memory access is diagnosed.

## H3 — Processes and user mode
- Context switching.
- Threads and scheduler.
- Ring 3 transition.
- User address spaces.
- Syscall entry/dispatch.
- ELF user-program loader.

Acceptance: at least two isolated user programs execute and invoke documented system calls.

## H4 — Storage
- PCI enumeration.
- VirtIO block driver.
- Initramfs.
- VFS.
- Basic filesystem support.

Acceptance: user-space programs can list, read and write files through documented interfaces.

## H5 — Userland
- Init process.
- Minimal runtime/library.
- Shell.
- Process lifecycle tools.
- Basic file utilities.

Acceptance: Hydrogen boots into its own user space and launches independent programs.

## H6 — Graphics
- Framebuffer abstraction.
- Software renderer.
- Input event model.
- Window surfaces.
- Compositor/window server.
- Basic graphical applications.

Acceptance: a user can interact with multiple native windows using keyboard and mouse.

## H7 — Hydrogen Language
- Language specification.
- Lexer and parser.
- AST and semantic analysis.
- Type checker.
- IR.
- LLVM-based code generation.
- Linker integration and standard library.

Acceptance: a `.h2` program compiles to a Hydrogen-compatible executable and runs on Hydrogen.

## H8 — DOOM
- Port DoomGeneric.
- Implement platform functions.
- Load WAD data from Hydrogen filesystem.
- Connect keyboard, timer and framebuffer.
- Profile and fix stability/performance issues.

Acceptance: user can launch a game, navigate menus, play a level and exit cleanly. Use Freedoom or other legally distributable data.

## H9 — Maturity
- Audio.
- Networking.
- SMP.
- Improved security.
- HydrogenFS, if justified.
- Native development tools.
- Self-hosting compiler.
- Physical hardware testing.

Acceptance: define separate release criteria for each supported hardware profile and feature.
