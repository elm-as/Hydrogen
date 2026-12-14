#!/usr/bin/env bash
# Boot a Hydrogen ISO in QEMU through UEFI firmware (q35 machine).
#
# Usage: tools/qemu.sh <iso> <mode> [extra qemu args...]
#   run       window + serial on this terminal
#   headless  no display, serial on this terminal
#   debug     like run, but the CPU starts paused and a GDB stub listens on
#             tcp::1234 (override with HYDROGEN_GDB_PORT)
#
# Each run starts from a fresh copy of the UEFI variable store, so no NVRAM
# state leaks from one run to the next. QEMU replaces this script's process
# (exec), so a caller that started it in the background can stop it by pid.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: qemu.sh <iso> <run|headless|debug> [qemu args...]}"
mode="${2:?usage: qemu.sh <iso> <run|headless|debug> [qemu args...]}"
shift 2

if [ ! -f "$iso" ]; then
    echo "qemu.sh: ISO not found: $iso" >&2
    exit 1
fi

code="$(hydrogen_find_ovmf_code)" || { echo "qemu.sh: x86-64 UEFI firmware not found (set HYDROGEN_OVMF_CODE)" >&2; exit 1; }
vars_template="$(hydrogen_find_ovmf_vars)" || { echo "qemu.sh: UEFI variable store not found (set HYDROGEN_OVMF_VARS)" >&2; exit 1; }

run_dir="$(dirname "$iso")"
vars="$run_dir/ovmf-vars-$mode.fd"
cp "$vars_template" "$vars"

# Data disk (ADR 0009): HYDROGEN_DISK names a raw image; without it a
# blank 1 MiB scratch image is used so the VirtIO device is always present
# and the kernel's "no FAT32 volume" path is exercised.
disk="${HYDROGEN_DISK:-}"
if [ -z "$disk" ]; then
    disk="${iso%.iso}-$mode-blank.img"
    head -c 1048576 /dev/zero > "$disk"
fi

args=(
    -machine q35
    -cpu qemu64
    -m 256M
    -no-reboot
    -drive "if=pflash,format=raw,unit=0,readonly=on,file=$(hydrogen_native_path "$code")"
    -drive "if=pflash,format=raw,unit=1,file=$(hydrogen_native_path "$vars")"
    -cdrom "$(hydrogen_native_path "$iso")"
    -drive "if=none,id=hd0,format=raw,file=$(hydrogen_native_path "$disk")"
    -device virtio-blk-pci,drive=hd0,disable-legacy=on
    -boot d
)

# Sound card (ADR 0014). HYDROGEN_AUDIODEV picks where its output goes,
# e.g. "wav,path=out.wav" in tests; by default the PC speakers in run
# mode and nowhere otherwise.
if [ -n "${HYDROGEN_AUDIODEV:-}" ]; then
    audiodev="$HYDROGEN_AUDIODEV"
elif [ "$mode" = run ]; then
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) audiodev=dsound ;;
        Darwin) audiodev=coreaudio ;;
        *) audiodev=pa ;;
    esac
else
    audiodev=none
fi
args+=(-audiodev "$audiodev,id=snd0" -device AC97,audiodev=snd0)

case "$mode" in
    run)      args+=(-serial stdio) ;;
    headless) args+=(-display none -serial stdio) ;;
    debug)    args+=(-serial stdio -S -gdb "tcp:127.0.0.1:${HYDROGEN_GDB_PORT:-1234}") ;;
    *)        echo "qemu.sh: unknown mode '$mode'" >&2; exit 2 ;;
esac

exec qemu-system-x86_64 "${args[@]}" "$@"
