#!/usr/bin/env bash
# Assemble a UEFI-bootable Hydrogen ISO.
# Usage: tools/make-iso.sh <kernel-elf> <limine.conf> <limine-dir> <out.iso> [module...]
# Modules are copied to /boot/modules/ and must be listed in limine.conf.
# File dates come from SOURCE_DATE_EPOCH so that the ISO is reproducible.
set -euo pipefail

kernel="${1:?usage: make-iso.sh <kernel> <conf> <limine-dir> <out.iso> [module...]}"
conf="${2:?}"
limine="${3:?}"
out="${4:?}"
shift 4

root="${out%.iso}.root"
rm -rf "$root"
mkdir -p "$root/boot/limine" "$root/EFI/BOOT"
cp "$kernel" "$root/boot/hydrogen.elf"
cp "$conf" "$root/boot/limine/limine.conf"
cp "$limine/limine-uefi-cd.bin" "$limine/LICENSE" "$root/boot/limine/"
cp "$limine/BOOTX64.EFI" "$root/EFI/BOOT/BOOTX64.EFI"
if [ "$#" -gt 0 ]; then
    mkdir -p "$root/boot/modules"
    cp "$@" "$root/boot/modules/"
fi

# xorriso applies SOURCE_DATE_EPOCH to volume dates only; pin file dates too.
epoch="${SOURCE_DATE_EPOCH:-0}"
find "$root" -exec touch -h -d "@$epoch" {} +

xorriso -as mkisofs -R -r -J -V HYDROGEN \
    --efi-boot boot/limine/limine-uefi-cd.bin \
    -efi-boot-part --efi-boot-image --protective-msdos-label \
    "$root" -o "$out" 2> "${out%.iso}.xorriso.log" \
    || { cat "${out%.iso}.xorriso.log" >&2; exit 1; }
