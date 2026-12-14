#!/usr/bin/env bash
# H3 acceptance: boot the ISO and check, from the serial log, that the user
# programs (user/apps/) ran in ring 3 the way ADR 0008 requires:
#   - ping and pong both finish and their output interleaves (concurrency);
#   - ping finishes while spin, which makes no system call, is still
#     running (preemption by the timer);
#   - two isolate processes use the same virtual address and each keeps its
#     own value (separate address spaces);
#   - badptr gets EFAULT/ENOSYS, is killed on touching kernel memory, and
#     the system keeps running;
#   - exit statuses are reported (pong returns 7, badptr dies with 128+14);
#   - every frame and heap byte is returned after all programs exit.
#
# Usage: tools/test-user.sh <iso>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
iso="${1:?usage: test-user.sh <iso>}"

"$here/test-boot.sh" "$iso" >/dev/null
log="$(tr -d '\r' < "${iso%.iso}-serial.log" | sed 's/\x1b\[[0-9;?=]*[A-Za-z]//g')"

failures=0
check() {
    if eval "$2"; then
        echo "  ok    $1"
    else
        echo "  FAIL  $1"
        failures=$((failures + 1))
    fi
}
has() { grep -qE -- "$1" <<<"$log"; }
line_of() { grep -nE -- "$1" <<<"$log" | head -n 1 | cut -d: -f1; }

echo "test-user:"
check "FPU/SSE state kept per process (ADR 0013): two rounding modes, exact sums" \
    'has "^\[fputest a\] FPU state preserved$" && has "^\[fputest b\] FPU state preserved$" && has "^\[fputest\] both processes kept their FPU state$"'
check "hylibc checks pass (ADR 0013)" \
    'has "^\[libctest\] [0-9]+ checks, 0 failures$"'
check "ping printed 5 lines and finished" \
    '[ "$(grep -cE "^\[ping\] [1-5]/5" <<<"$log")" -eq 5 ] && has "^\[ping\] done"'
check "pong printed 5 lines and finished" \
    '[ "$(grep -cE "^\[pong\] [1-5]/5" <<<"$log")" -eq 5 ] && has "^\[pong\] done"'
check "ping and pong interleave" \
    '[ "$(line_of "^\[pong\] 1/5")" -lt "$(line_of "^\[ping\] 5/5")" ] && [ "$(line_of "^\[ping\] 1/5")" -lt "$(line_of "^\[pong\] 5/5")" ]'
check "spin is preempted (ping finishes while spin runs)" \
    '[ "$(line_of "^\[spin\] start")" -lt "$(line_of "^\[ping\] done")" ] && [ "$(line_of "^\[ping\] done")" -lt "$(line_of "^\[spin\] done")" ]'
check "two isolate processes kept their own value at the same address" \
    '[ "$(grep -oE "^\[isolate\] pid [0-9]+ kept its value at 0x[0-9a-f]+" <<<"$log" | sed "s/pid [0-9]* //" | sort -u | wc -l)" -eq 1 ] && [ "$(grep -cE "^\[isolate\] pid [0-9]+ kept its value" <<<"$log")" -eq 2 ]'
check "no isolate or badptr failure" '! has "^\[(isolate|badptr)\] FAIL"'
check "bad pointers rejected with EFAULT, unknown call with ENOSYS" \
    'has "^\[badptr\] bad pointers rejected with EFAULT, unknown call ENOSYS"'
check "badptr killed on reading kernel memory" \
    'has "pid [0-9]+ \(badptr\) killed: exception #PF page fault at 0x[0-9a-f]+, address 0xffffffff80000000"'
check "badptr exit status 142 (128 + #PF)" 'has "\(badptr\) exited with status 142"'
check "badptr never read kernel memory" '! has "\[badptr\] FAIL: read kernel memory"'
check "pong exit status 7 reported" 'has "\(pong\) exited with status 7"'
check "system kept running after the kill" \
    '[ "$(line_of "\(badptr\) killed")" -lt "$(line_of "HYDROGEN_BOOT_OK")" ]'
check "no frame or heap leak after all programs exit" \
    'has "only init left; leaked 0 frames, 0 heap bytes"'

if [ "$failures" -ne 0 ]; then
    echo "test-user: FAIL ($failures check(s)); user-mode lines of the log:" >&2
    grep -E "^\[(proc|ping|pong|spin|isolate|badptr)\]" <<<"$log" >&2 || true
    exit 1
fi
echo "test-user: PASS"
