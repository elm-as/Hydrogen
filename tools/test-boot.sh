#!/usr/bin/env bash
# Boot smoke test: boot an ISO headless through UEFI and watch COM1.
#
# Usage: tools/test-boot.sh <iso> [expected-marker]
#   Passes (exit 0) when the expected marker shows up on the serial port.
#   Fails (exit 1) when the kernel prints HYDROGEN_BOOT_FAILED or
#   HYDROGEN_PANIC (override with HYDROGEN_FAIL_MARKERS, an ERE), when QEMU exits
#   on its own, or when nothing matches before the timeout.
#
# Environment: HYDROGEN_BOOT_TIMEOUT (seconds, default 120; the bundled edk2 alone needs 15-25 s to print anything).
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-boot.sh <iso> [expected-marker]}"
expect="${2:-HYDROGEN_BOOT_OK}"
fail_marker="${HYDROGEN_FAIL_MARKERS:-HYDROGEN_BOOT_FAILED|HYDROGEN_PANIC}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
log="${iso%.iso}-serial.log"
pidfile="${iso%.iso}-qemu.pid"

# Separate files: a native Windows program writing stdout and stderr to the
# same file makes the two streams overwrite each other.
: > "$log"
rm -f "$pidfile"
"$here/qemu.sh" "$iso" headless -pidfile "$(hydrogen_native_path "$pidfile")" \
    > "$log" 2> "$log.stderr" &
qemu_pid=$!

stopped_cleanly=yes
stop_qemu() {
    hydrogen_stop_qemu "$pidfile" "$qemu_pid" || stopped_cleanly=no
}
trap stop_qemu EXIT

result=""
first_output=""
start=$SECONDS
while [ $((SECONDS - start)) -lt "$timeout" ]; do
    if [ -z "$first_output" ] && [ -s "$log" ]; then
        first_output=$((SECONDS - start))
    fi
    if grep -q "$expect" "$log"; then
        result=pass
        break
    fi
    if grep -qE "$fail_marker" "$log"; then
        result="fail: kernel reported $(grep -aoE "$fail_marker" "$log" | head -n 1)"
        break
    fi
    if ! kill -0 "$qemu_pid" 2>/dev/null; then
        result="fail: QEMU exited before the marker appeared"
        break
    fi
    sleep 0.5
done
elapsed=$((SECONDS - start))
stop_qemu
trap - EXIT

if [ "$stopped_cleanly" = no ]; then
    echo "test-boot: FAIL (QEMU could not be stopped; pid in $pidfile)" >&2
    exit 1
fi

if [ -z "$result" ]; then
    if [ -z "$first_output" ]; then
        # Not even the firmware wrote anything: QEMU never really started.
        result="fail: no serial output at all within ${timeout}s (QEMU or firmware did not start)"
    else
        result="fail: no '$expect' within ${timeout}s"
    fi
fi

if [ "$result" = pass ]; then
    echo "test-boot: PASS ('$expect' after ~${elapsed}s, first serial output after ~${first_output:-?}s, log: $log)"
    exit 0
fi

echo "test-boot: FAIL ($result, log: $log)" >&2
echo "----- last serial output -----" >&2
tail -n 25 "$log" | tr -d '\r' >&2
if [ -s "$log.stderr" ]; then
    echo "----- QEMU stderr -----" >&2
    cat "$log.stderr" >&2
fi
exit 1
