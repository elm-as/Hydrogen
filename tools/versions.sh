# Pinned host toolchain and boot dependencies for Hydrogen.
# Sourced by the other scripts in tools/. Rationale: docs/adr/0006-host-toolchain.md
# Changing a value here is a toolchain change: record it in the ADR.

HYDROGEN_PIN_CLANG="22.1.8"
HYDROGEN_PIN_LLD="22.1.8"
HYDROGEN_PIN_LLVM_TOOLS="22.1.8"
HYDROGEN_PIN_MAKE="4.4.1"
HYDROGEN_PIN_XORRISO="1.5.6"
HYDROGEN_PIN_QEMU="11.1.0"
HYDROGEN_PIN_GDB="17.2"

# Limine bootloader, official binary release.
HYDROGEN_LIMINE_VERSION="12.11.3"
HYDROGEN_LIMINE_URL="https://github.com/Limine-Bootloader/Limine/releases/download/v${HYDROGEN_LIMINE_VERSION}/limine-binary.tar.gz"
HYDROGEN_LIMINE_SHA256="1bd3116e73f58024abd4b288e6045aa5b2b74a3be5326820c7b06a0a9a6d30e6"

# Freedoom Phase 1 game data for DOOM (BSD-3-Clause, ADR 0013).
HYDROGEN_FREEDOOM_VERSION="0.13.0"
HYDROGEN_FREEDOOM_URL="https://github.com/freedoom/freedoom/releases/download/v${HYDROGEN_FREEDOOM_VERSION}/freedoom-${HYDROGEN_FREEDOOM_VERSION}.zip"
HYDROGEN_FREEDOOM_SHA256="3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59"
