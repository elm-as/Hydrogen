# ADR 0001 — Initial Kernel Architecture

- **Status:** Proposed
- **Date:** 2026-12-13
- **Decision owners:** Hydrogen project maintainers

## Context
Hydrogen needs a kernel architecture that supports a modern operating-system design while remaining feasible for a small project developed incrementally with AI assistance.

The project requires protected user applications, graphics, storage, drivers, a native language runtime and a future DOOM port.

## Options
1. **Monolithic kernel:** core services and drivers execute in kernel space.
2. **Microkernel:** minimal kernel; drivers and services execute as user-space servers.
3. **Modular monolithic kernel:** monolithic execution model with strict internal module boundaries and interfaces.

## Proposed decision
Start with a modular monolithic kernel. Keep the design boundaries clear so that selected services can move to user space later.

## Rationale
- Reduces initial IPC and service-management complexity.
- Makes early driver and kernel integration more direct.
- Supports a clear separation between Ring 0 and Ring 3 applications.
- Allows architectural evolution without requiring a microkernel from the first milestone.

## Consequences
- A fault in a kernel-mode driver can still crash the system.
- Module interfaces and ownership rules must be explicit.
- User/kernel boundaries remain mandatory.
- Revisit this decision after process isolation, IPC and initial drivers are implemented.

## Reconsider when
A concrete reliability, security, maintainability or driver-isolation requirement demonstrates that a microkernel or hybrid design provides a material benefit.
