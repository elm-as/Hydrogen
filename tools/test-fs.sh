#!/usr/bin/env bash
# H4 acceptance (ADR 0009): boot twice on the same fresh FAT32 disk image.
#   - boot 1: fstest lists and reads the initramfs, checks the error codes,
#     writes, reads back, seeks, appends and deletes files on /data, and
#     stores a boot counter;
#   - boot 2: the counter written by boot 1 is found and incremented
#     (persistence);
#   - afterwards fsck.fat, an independent implementation, finds the
#     image consistent and lists the counter file but no work files.
# Usage: tools/test-fs.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
iso="${1:?usage: test-fs.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
mkdir -p "$work"
disk="$work/fs-disk.img"
rm -f "$disk"
"$mkfat32" "$disk" 64 >/dev/null

failures=0
check() {
    if eval "$2"; then
        echo "  ok    $1"
    else
        echo "  FAIL  $1"
        failures=$((failures + 1))
    fi
}

boot() { # n
    local copy="$work/fs-boot$1.iso"
    cp "$iso" "$copy"
    HYDROGEN_DISK="$disk" "$here/test-boot.sh" "$copy" >/dev/null || return 1
    tr -d '\r' < "${copy%.iso}-serial.log" | sed 's/\x1b\[[0-9;?=]*[A-Za-z]//g' > "$work/fs-boot$1.log"
}

echo "test-fs:"
check "boot 1 reaches HYDROGEN_BOOT_OK" 'boot 1'
log1="$(cat "$work/fs-boot1.log" 2>/dev/null || true)"
check "PCI scan found the VirtIO block device" 'grep -qE "^\[pci\] .* 1af4:1042 class 01\.00" <<<"$log1"'
check "VirtIO disk size reported (64 MiB)" 'grep -qE "^\[virtio-blk\] .*: 131072 sectors \(64 MiB\)" <<<"$log1"'
check "initramfs mounted at /" 'grep -qE "^\[vfs\] / : initramfs" <<<"$log1"'
check "FAT32 mounted at /data" 'grep -qE "^\[vfs\] /data : FAT32 on virtio0" <<<"$log1"'
check "ls / shows bin/ data/ etc/" 'grep -qE "^\[fstest\] ls /: bin/ data/ etc/" <<<"$log1"'
check "ls /bin lists the programs" 'grep -qE "^\[fstest\] ls /bin: .*fstest .*ping" <<<"$log1"'
check "/etc/motd read from the initramfs" 'grep -qE "^\[fstest\] /etc/motd: Welcome to Hydrogen\." <<<"$log1"'
check "files created on /data are listed" 'grep -qE "^\[fstest\] ls /data/hydrogen/work: (data\.bin Second File\.txt|Second File\.txt data\.bin)" <<<"$log1"'
check "first boot on this disk" 'grep -qE "^\[fstest\] boot 1 on this disk" <<<"$log1"'
check "every fstest check passed" 'grep -qE "^\[fstest\] all checks passed" <<<"$log1" && ! grep -q "\[fstest\] FAIL" <<<"$log1"'
check "no leak after the programs exit" 'grep -qE "only init left; leaked 0 frames, 0 heap bytes" <<<"$log1"'

check "boot 2 reaches HYDROGEN_BOOT_OK" 'boot 2'
log2="$(cat "$work/fs-boot2.log" 2>/dev/null || true)"
check "boot 2 finds the counter written by boot 1" 'grep -qE "^\[fstest\] boot 2 on this disk" <<<"$log2"'
check "every fstest check passed on boot 2" 'grep -qE "^\[fstest\] all checks passed" <<<"$log2"'

check "fsck.fat finds the disk consistent" '"$here/fsck-image.sh" "$disk" >/dev/null 2>&1'
# Independent view of the disk: fsck.fat lists every file it checks.
dd if="$disk" of="$work/fs-vol.img" bs=512 skip=2048 status=none
listing="$(fsck.fat -n -l "$work/fs-vol.img" 2>&1 | tr -d '\r' || true)"
rm -f "$work/fs-vol.img"
check "fsck.fat sees /hydrogen/boot count.txt" 'grep -qiE "/hydrogen/boot count\.txt" <<<"$listing"'
check "fsck.fat sees no leftover work files" '! grep -qiE "/hydrogen/work" <<<"$listing"'

if [ "$failures" -ne 0 ]; then
    echo "test-fs: FAIL ($failures check(s))" >&2
    grep -hE "^\[(pci|virtio-blk|vfs|fstest|proc)\]" "$work"/fs-boot*.log >&2 || true
    exit 1
fi
echo "test-fs: PASS"
