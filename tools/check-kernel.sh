#!/usr/bin/env bash
# Static checks on the kernel ELF: format, architecture, load address,
# segment permissions, Limine request section and debug information.
# Usage: tools/check-kernel.sh <kernel-elf>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

elf="${1:?usage: check-kernel.sh <kernel-elf>}"
failures=0

check() {
    local what="$1"; shift
    if "$@" >/dev/null 2>&1; then
        echo "  ok    $what"
    else
        echo "  FAIL  $what"
        failures=$((failures + 1))
    fi
}

header="$(llvm-readelf --file-header "$elf")"
sections="$(llvm-readelf --section-headers "$elf")"
segments="$(llvm-readelf --program-headers "$elf")"

entry="$(printf '%s\n' "$header" | awk '/Entry point address/ {print $4}')"

echo "check-kernel: $elf"
check "ELF64"                       grep -q "Class:.*ELF64" <<<"$header"
check "x86-64 machine"              grep -q "Machine:.*X86-64" <<<"$header"
check "static executable (EXEC)"    grep -q "Type:.*EXEC" <<<"$header"
# Bash arithmetic is signed, so compare the 16-digit hex strings instead.
entry_hex="${entry#0x}"
check "entry $entry >= 0xffffffff80000000" \
    bash -c '[ ${#0} -eq 16 ] && [[ "$0" > "ffffffff7fffffff" ]]' "$entry_hex"
check "kmain is the entry point"    bash -c "llvm-nm '$elf' | grep -qi '^${entry#0x} T kmain\$'"
check "Limine request section"      grep -q "\.limine_requests" <<<"$sections"
check "debug info present"          grep -q "\.debug_info" <<<"$sections"
check "no dynamic section"          bash -c "! grep -q 'DYNAMIC' <<<\"\$0\"" "$segments"
check "no interpreter"              bash -c "! grep -q 'INTERP' <<<\"\$0\"" "$segments"
check "no writable+executable segment" \
    bash -c "! awk '/LOAD/ && \$7 ~ /W/ && \$7 ~ /E/' <<<\"\$0\" | grep -q ." "$segments"

if [ "$failures" -ne 0 ]; then
    echo "check-kernel: $failures check(s) failed" >&2
    exit 1
fi
echo "check-kernel: PASS"
