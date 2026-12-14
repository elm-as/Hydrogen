#!/usr/bin/env bash
# Compare the host tools found on PATH with the pinned versions in versions.sh.
# Exit 1 on any missing tool or version mismatch, unless
# HYDROGEN_ALLOW_TOOL_MISMATCH=1 (then mismatches are only reported).
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=versions.sh
. "$here/versions.sh"
# shellcheck source=env.sh
. "$here/env.sh"

problems=0

check_tool() {
    local name="$1" pinned="$2" cmd="$3" found
    if ! command -v "${cmd%% *}" >/dev/null 2>&1; then
        printf '  %-12s MISSING (want %s)\n' "$name" "$pinned"
        problems=$((problems + 1))
        return
    fi
    found="$(eval "$cmd" 2>&1 | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?' | head -n 1 || true)"
    if [ "$found" = "$pinned" ]; then
        printf '  %-12s %s\n' "$name" "$found"
    else
        printf '  %-12s %s  MISMATCH (pinned %s)\n' "$name" "${found:-unknown}" "$pinned"
        problems=$((problems + 1))
    fi
}

echo "check-toolchain:"
check_tool clang      "$HYDROGEN_PIN_CLANG"      "clang --version"
check_tool ld.lld     "$HYDROGEN_PIN_LLD"        "ld.lld --version | sed 's/^LLD //'"
check_tool llvm-tools "$HYDROGEN_PIN_LLVM_TOOLS" "llvm-readelf --version | sed -n 2p"
check_tool make       "$HYDROGEN_PIN_MAKE"       "make --version"
check_tool xorriso    "$HYDROGEN_PIN_XORRISO"    "xorriso -version | sed -n 1p | sed 's/^GNU xorriso //'"
check_tool qemu       "$HYDROGEN_PIN_QEMU"       "qemu-system-x86_64 --version"
check_tool gdb        "$HYDROGEN_PIN_GDB"        "gdb --version | sed -n 1p | sed 's/^GNU gdb (GDB) //'"

if code="$(hydrogen_find_ovmf_code)"; then
    printf '  %-12s %s\n' "uefi-code" "$code"
else
    printf '  %-12s MISSING\n' "uefi-code"
    problems=$((problems + 1))
fi

if [ "$problems" -ne 0 ]; then
    if [ "${HYDROGEN_ALLOW_TOOL_MISMATCH:-0}" = 1 ]; then
        echo "check-toolchain: $problems problem(s), ignored (HYDROGEN_ALLOW_TOOL_MISMATCH=1)"
        exit 0
    fi
    echo "check-toolchain: $problems problem(s); see docs/BUILDING.md" >&2
    exit 1
fi
echo "check-toolchain: PASS"
