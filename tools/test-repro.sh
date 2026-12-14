#!/usr/bin/env bash
# Reproducibility test: build the kernel and ISO twice from scratch in two
# separate build directories and require byte-identical results.
# Usage: tools/test-repro.sh   (run from the repository root)
set -euo pipefail

make_cmd="${MAKE:-make}"
work="build/repro"

rm -rf "$work"
mkdir -p "$work"
for side in a b; do
    "$make_cmd" --no-print-directory BUILD="$work/$side" iso > "$work/build-$side.log" 2>&1 \
        || { echo "test-repro: FAIL (build $side failed, see $work/build-$side.log)" >&2; exit 1; }
done

status=0
for f in hydrogen.elf hydrogen.iso; do
    a="$(sha256sum "$work/a/$f" | cut -d' ' -f1)"
    b="$(sha256sum "$work/b/$f" | cut -d' ' -f1)"
    if [ "$a" = "$b" ]; then
        echo "  ok    $f  $a"
    else
        echo "  FAIL  $f differs: $a vs $b" >&2
        status=1
    fi
done

[ "$status" -eq 0 ] && echo "test-repro: PASS" || echo "test-repro: FAIL" >&2
exit "$status"
