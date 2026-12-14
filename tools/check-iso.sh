#!/usr/bin/env bash
# Check that the ISO holds exactly the expected files: the Limine UEFI loader,
# its config and license, the Hydrogen kernel and its user programs. Anything else (a foreign
# kernel, a stray initrd...) fails the check.
# Usage: tools/check-iso.sh <iso>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: check-iso.sh <iso>}"

expected="$(cat <<'EOF'
/EFI/BOOT/BOOTX64.EFI
/boot/hydrogen.elf
/boot/limine/LICENSE
/boot/limine/limine-uefi-cd.bin
/boot/limine/limine.conf
/boot/modules/badptr.elf
/boot/modules/isolate.elf
/boot/modules/ping.elf
/boot/modules/pong.elf
/boot/modules/spin.elf
EOF
)"

actual="$(xorriso -indev "$iso" -find / -type f 2>/dev/null | tr -d "'\r" | LC_ALL=C sort)"

if [ "$actual" != "$expected" ]; then
    echo "check-iso: FAIL, unexpected ISO contents" >&2
    diff <(printf '%s\n' "$expected") <(printf '%s\n' "$actual") >&2 || true
    exit 1
fi

if ! xorriso -indev "$iso" -report_el_torito plain 2>/dev/null | grep -q "UEFI"; then
    echo "check-iso: FAIL, no UEFI El Torito boot image" >&2
    exit 1
fi

echo "check-iso: PASS ($(printf '%s\n' "$actual" | wc -l) files, UEFI boot image present)"
