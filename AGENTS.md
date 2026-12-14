# HYDROGEN — Agent Engineering Instructions

## Mission
Build Hydrogen, an independent x86-64 operating system that boots directly through UEFI and does not use the Linux, BSD, or another existing OS kernel as its foundation.

## Non-negotiable constraints
- The target is a freestanding operating system, not a Linux distribution or hosted application.
- Never link against the host libc or rely on host OS system calls in kernel code.
- Keep kernel code, user-space code, host tools, and build scripts clearly separated.
- Do not claim a feature works unless its acceptance tests pass.
- Never fabricate build, boot, or test results.
- Do not silently replace a planned subsystem with an external OS component.
- Third-party libraries are permitted only when their purpose, version, license, and architectural role are documented.
- Keep generated artifacts out of source directories.

## Architecture policy
- Initial target: x86-64, UEFI, Limine boot protocol, ELF64.
- Initial kernel language: freestanding C17 plus x86-64 assembly.
- Kernel architecture: provisionally modular monolithic. Do not make irreversible decisions until documented in an ADR.
- Applications must eventually run in Ring 3 with isolated address spaces.
- Initial graphics path: boot-provided framebuffer and software rendering.
- Initial storage path: initramfs, then VirtIO block and a VFS.
- Hydrogen Language is a first-class project, but it must not delay a working kernel and user-space foundation.
- LLVM may be used as an initial code-generation backend. The Hydrogen frontend and language specification must remain project-owned.

## Required workflow
Before each task:
1. Inspect the repository and relevant documentation.
2. Identify dependencies and assumptions.
3. State a small implementation plan.
4. Define observable acceptance criteria.
5. Implement the smallest coherent increment.
6. Build and run relevant tests.
7. Update documentation and tests.

If a task affects interfaces, memory layout, boot protocol, ABI, scheduling, or subsystem boundaries, propose an ADR before implementation.

## Testing and debugging
- Keep debug symbols in development builds.
- Prefer automated QEMU integration tests for boot and kernel behavior.
- Preserve serial logging for early debugging.
- Test failure paths, not only successful paths.
- Do not advance a milestone while its acceptance criteria fail.
- Record exact commands and outcomes.

## Git discipline
- Use small, meaningful commits.
- Do not commit broken milestones.
- Do not commit build outputs unless explicitly required.
- Never rewrite or delete user work without asking.

## Reporting
At the end of each task, report:
- Files changed.
- Design decisions made.
- Commands executed.
- Tests passed and failed.
- Known limitations.
- Recommended next task.

If blocked, explain the precise blocker and offer the smallest viable alternatives.
