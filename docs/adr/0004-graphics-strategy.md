# ADR 0004 — Initial Graphics Strategy

- **Status:** Proposed
- **Date:** 2026-12-13

## Context
Hydrogen requires a native graphical environment, but accelerated GPU support would substantially increase early driver complexity.

## Proposed decision
Begin with the boot-provided framebuffer and a software renderer. Define a graphics abstraction that does not expose framebuffer-specific details to applications.

## Consequences
- Initial graphics are expected to be 2D and software-rendered.
- Windowing and compositing depend on stable process, memory and input facilities.
- GPU acceleration is deferred until a supported device and driver strategy are selected.
