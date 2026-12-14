#!/usr/bin/env bash
# Failure-path tests for the test harness itself. A check that can only say
# PASS proves nothing, so every case below must be reported as FAIL:
#   1. boot test on the real ISO, waiting for a marker the kernel never prints;
#   2. boot test on an ISO built from the same tree with the kernel removed;
#   3. ISO content check on that kernel-less ISO;
#   4. kernel ELF check on a file that is not the kernel (Limine's PE loader).
#
# Usage: tools/test-negative.sh <iso-root> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso_root="${1:?usage: test-negative.sh <iso-root> <work-dir>}"
work="${2:?usage: test-negative.sh <iso-root> <work-dir>}"
good_iso="$(dirname "$iso_root")/hydrogen.iso"
export HYDROGEN_BOOT_TIMEOUT="${HYDROGEN_NEGATIVE_TIMEOUT:-40}"

rm -rf "$work"
mkdir -p "$work"

expect_failure() {
    local name="$1"; shift
    if "$@" > "$work/$name.out" 2>&1; then
        echo "test-negative: FAIL ($name was reported as PASS)" >&2
        cat "$work/$name.out" >&2
        exit 1
    fi
    echo "  ok    $name -> harness reported FAIL as expected"
}

echo "test-negative: (boot cases wait up to ${HYDROGEN_BOOT_TIMEOUT}s each)"

expect_failure "missing-marker" \
    "$here/test-boot.sh" "$good_iso" "HYDROGEN_MARKER_THAT_IS_NEVER_PRINTED"

cp -r "$iso_root" "$work/iso_root"
rm "$work/iso_root/boot/hydrogen.elf"
xorriso -as mkisofs -R -r -J -V HYDROGEN \
    --efi-boot boot/limine/limine-uefi-cd.bin \
    -efi-boot-part --efi-boot-image --protective-msdos-label \
    "$work/iso_root" -o "$work/no-kernel.iso" 2> "$work/xorriso.log"

expect_failure "no-kernel" "$here/test-boot.sh" "$work/no-kernel.iso"
expect_failure "iso-content" "$here/check-iso.sh" "$work/no-kernel.iso"
expect_failure "not-a-kernel" "$here/check-kernel.sh" "$iso_root/EFI/BOOT/BOOTX64.EFI"

echo "test-negative: PASS"
