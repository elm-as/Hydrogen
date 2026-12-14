#!/usr/bin/env bash
# Failure reporting test: boot kernels whose command line asks for a panic or
# a failed assertion, and require a useful report on the serial port:
# the HYDROGEN_PANIC marker, the message, the source location and a
# backtrace, and no HYDROGEN_BOOT_OK afterwards.
#
# Cases: panic and ASSERT (H1); page fault, divide error, invalid opcode,
# no-execute, write-protect, kernel stack overflow into the guard page
# (double fault on the IST stack) and heap double free (H2).
#
# Usage: tools/test-panic.sh <kernel-elf> <limine-dir> <work-dir> [module.elf...]
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
kernel="${1:?usage: test-panic.sh <kernel-elf> <limine-dir> <work-dir>}"
limine="${2:?}"
work="${3:?}"
shift 3
modules=("$@") # user programs listed in limine.conf must be on the ISO

mkdir -p "$work"
failures=0

run_case() {
    local name="$1" expect="$2" where="$3"
    local conf="$work/$name.conf" iso="$work/$name.iso"

    sed "s|^    path: .*|&\n    cmdline: hydrogen.test=$name|" "$here/../boot/limine.conf" > "$conf"
    "$here/make-iso.sh" "$kernel" "$conf" "$limine" "$iso" "${modules[@]}"

    # A panic is the expected outcome; reaching BOOT_OK is the failure.
    if ! HYDROGEN_FAIL_MARKERS="HYDROGEN_BOOT_OK|HYDROGEN_BOOT_FAILED" \
        "$here/test-boot.sh" "$iso" "system halted" > "$work/$name.out" 2>&1; then
        echo "  FAIL  $name: no complete panic report"
        cat "$work/$name.out"
        failures=$((failures + 1))
        return
    fi
    local log="${iso%.iso}-serial.log"
    local missing=""
    grep -aq "HYDROGEN_PANIC: $expect" "$log" || missing="$missing message"
    grep -aq "at \./kernel/src/$where:[0-9]" "$log" \
        || grep -aq "at kernel/src/$where:[0-9]" "$log" || missing="$missing location"
    grep -aqE "  #0 0xffffffff8" "$log" || missing="$missing backtrace"
    if [ -n "$missing" ]; then
        echo "  FAIL  $name: report lacks:$missing"
        tr -d '\r' < "$log" | grep -a -A8 "HYDROGEN_PANIC" | head -n 12
        failures=$((failures + 1))
    else
        echo "  ok    $name: $(tr -d '\r' < "$log" | grep -ao "HYDROGEN_PANIC: .*" | head -n 1)"
    fi
}

echo "test-panic:"
run_case panic "test panic requested on the command line" "kmain.c"
run_case assert "assertion failed: one == 2" "kmain.c"
# CPU exceptions (H2): reported from the IDT dispatcher.
run_case pagefault "exception #PF page fault at .*address 0x0000000000001000, not-present write kernel" "arch/x86_64/idt.c"
run_case divzero "exception #DE divide error" "arch/x86_64/idt.c"
run_case ud "exception #UD invalid opcode" "arch/x86_64/idt.c"
run_case nx "exception #PF page fault at .*protection-violation read kernel instruction-fetch" "arch/x86_64/idt.c"
run_case wp "exception #PF page fault at .*protection-violation write kernel" "arch/x86_64/idt.c"
run_case stackoverflow "exception #DF double fault" "arch/x86_64/idt.c"
run_case doublefree "kfree: double free of" "mm/heap.c"

if [ "$failures" -ne 0 ]; then
    echo "test-panic: FAIL ($failures case(s))" >&2
    exit 1
fi
echo "test-panic: PASS"
