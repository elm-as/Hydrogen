# ADR 0005 — DOOM as an Integration Test

- **Status:** Proposed
- **Date:** 2026-12-13

## Context
The project needs a demanding but achievable application target to validate the integration of user space, graphics, input, timers and storage.

## Proposed decision
Port DoomGeneric first. Consider Chocolate Doom only after the first port is stable.

## Dependencies
- User-mode executable loading.
- Required runtime functions.
- File access and WAD loading.
- Timer and sleep services.
- Keyboard input.
- Framebuffer or window surface.
- Application lifecycle management.

## Data and licensing
Use Freedoom or other legally distributable game data. Keep engine source licensing and game-data licensing distinct and documented.

## Acceptance
The game launches from Hydrogen, loads its data, displays its menu, accepts input, runs a level and exits cleanly.
