#!/usr/bin/env bash
# GDB attach test: start QEMU paused, attach GDB, break at kmain, check where
# the CPU stopped and that the kernel had not run before GDB let it go.
#
# Usage: tools/test-gdb.sh <iso> <kernel-elf>
# Environment: HYDROGEN_GDB_PORT (default 1234), HYDROGEN_BOOT_TIMEOUT (default 120).
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# Native Windows programs given the same file for stdout and stderr overwrite
# each other's output, so GDB goes through a pipe and QEMU's stderr gets its
# own file.
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-gdb.sh <iso> <kernel-elf>}"
kernel="${2:?usage: test-gdb.sh <iso> <kernel-elf>}"
port="${HYDROGEN_GDB_PORT:-1234}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
serial_log="${iso%.iso}-gdb-serial.log"
gdb_log="${iso%.iso}-gdb.log"
pidfile="${iso%.iso}-gdb-qemu.pid"

fail() {
    echo "test-gdb: FAIL ($1)" >&2
    for f in "$gdb_log" "$serial_log" "$serial_log.stderr"; do
        [ -f "$f" ] && { echo "----- $f -----" >&2; tail -n 20 "$f" | tr -d '\r' >&2; }
    done
    exit 1
}

: > "$serial_log"
rm -f "$pidfile"
HYDROGEN_GDB_PORT="$port" "$here/qemu.sh" "$iso" debug -display none \
    -pidfile "$(hydrogen_native_path "$pidfile")" \
    > "$serial_log" 2> "$serial_log.stderr" &
qemu_pid=$!
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-gdb: WARNING, QEMU still running" >&2' EXIT

# Paused CPU: give QEMU a moment, then make sure the kernel produced nothing.
sleep 2
kill -0 "$qemu_pid" 2>/dev/null || fail "QEMU exited early"
if grep -q "Hydrogen" "$serial_log"; then
    fail "kernel ran before GDB attached: QEMU was not paused"
fi

# The stub may need a little longer to listen; retry the connection.
attempt=0
while :; do
    attempt=$((attempt + 1))
    timeout "$timeout" gdb -batch -nx \
        -ex "set confirm off" \
        -ex "file $(hydrogen_native_path "$kernel")" \
        -ex "target remote tcp:127.0.0.1:$port" \
        -ex "hbreak kmain" \
        -ex "continue" \
        -ex "info symbol \$pc" \
        -ex "kill" \
        2>&1 | cat > "$gdb_log" || true
    sed -i 's/\r$//' "$gdb_log"   # MinGW GDB writes CRLF
    if grep -q "Connection refused\|Connection timed out" "$gdb_log" && [ "$attempt" -lt 5 ]; then
        sleep 1
        continue
    fi
    break
done

# GDB 17 in batch mode does not print "Remote debugging using"; the first
# stop location is the proof of attachment. A CPU that was really paused at
# power-on sits on the x86 reset vector (CS base 0xffff0000, IP 0xfff0).
grep -qE "^0x[0-9a-f]+ in " "$gdb_log" || fail "GDB could not attach to 127.0.0.1:$port"
grep -qE "^0x0*fff0 in " "$gdb_log" || fail "CPU was not paused at the reset vector"
grep -q "^kmain.* in section .text" "$gdb_log" || fail "CPU did not stop in kmain"

# Stopped at the first instruction of kmain: nothing may have been printed yet.
if grep -q "HYDROGEN_BOOT_OK" "$serial_log"; then
    fail "kernel finished before the breakpoint was hit"
fi

echo "test-gdb: PASS (attached on port $port, stopped at: $(grep '^kmain' "$gdb_log"))"
