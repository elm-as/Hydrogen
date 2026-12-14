#!/usr/bin/env bash
# Check a disk image with fsck.fat (dosfstools), read-only. The image may
# be a bare FAT32 volume or an MBR disk whose first partition is FAT32.
# Usage: tools/fsck-image.sh <image>
set -euo pipefail
img="${1:?usage: fsck-image.sh <image>}"

offset=0
if [ "$(od -An -tx1 -j 82 -N 5 "$img" | tr -d ' \n')" != "4641543332" ]; then
    # Not a FAT32 boot sector: use the first MBR partition.
    start=$(od -An -tu4 -j 454 -N 4 "$img" | tr -d ' ')
    offset=$((start * 512))
fi
vol="$img"
if [ "$offset" -ne 0 ]; then
    vol="$img.vol"
    dd if="$img" of="$vol" bs=512 skip=$((offset / 512)) status=none
fi
if out="$(fsck.fat -n -v "$vol" 2>&1)"; then
    echo "fsck-image: PASS ($img: $(grep -aE "files, [0-9]+/[0-9]+ clusters" <<<"$out" | tail -n 1))"
    rc=0
else
    echo "fsck-image: FAIL ($img)" >&2
    echo "$out" >&2
    rc=1
fi
[ "$vol" = "$img" ] || rm -f "$vol"
exit $rc
