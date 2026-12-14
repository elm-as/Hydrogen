# ADR 0002 — Initial Bootloader

- **Status:** Proposed
- **Date:** 2026-12-13

## Context
Hydrogen needs a reliable UEFI boot path while the project focuses on kernel development.

## Proposed decision
Use Limine and its documented boot protocol for the initial development stages.

## Rationale
This avoids spending the first milestone implementing firmware loading and boot protocol details before the kernel exists.

## Consequences
- Hydrogen remains responsible for its own kernel and operating-system services.
- Limine is a boot dependency and must be version-pinned.
- The boot protocol version and configuration must be documented.
- A custom bootloader is optional future work, not a prerequisite for OS independence.

## Pinned version (2026-12-14, proposed with ADR 0006)
- Limine 12.11.3, official binary release, SHA-256 pinned in `tools/versions.sh`.
- Protocol header: limine-protocol commit `877c2d4c`, kernel requests **base revision 6** and halts with `HYDROGEN_BOOT_FAILED` on serial if the bootloader does not accept it.
- Boot media: UEFI-only ISO (`BOOTX64.EFI` + `limine-uefi-cd.bin` as El Torito EFI image). Legacy BIOS boot is not supported.
- Config: `boot/limine.conf`, installed as `/boot/limine/limine.conf`; `serial: yes` and `verbose: yes` so the boot path stays visible on COM1.

## Reconsider when
A concrete requirement cannot be met by the selected Limine version or protocol.
