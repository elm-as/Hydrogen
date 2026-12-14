#!/usr/bin/env bash
# Framebuffer test: boot headless, wait for HYDROGEN_BOOT_OK, take a QEMU
# screendump and check pixels that only the Hydrogen kernel draws:
#   - the accent banner bar at the top (0x00A0E0),
#   - the HYDROGEN logo in the accent colour under the bar, when it fits;
#   - console text in the foreground colour (0xE6E6E6) on the first log line,
#   - the console background (0x101820) in the bottom-right corner.
#
# Usage: tools/test-fb.sh <iso>
# Environment: HYDROGEN_BOOT_TIMEOUT (default 120), HYDROGEN_MONITOR_PORT (default 4444).
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-fb.sh <iso>}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4444}"
base="${iso%.iso}-fb"
log="$base-serial.log"
pidfile="$base-qemu.pid"
shot="$base.ppm"

fail() {
    echo "test-fb: FAIL ($1)" >&2
    exit 1
}

rm -f "$pidfile" "$shot"
: > "$log"
"$here/qemu.sh" "$iso" headless \
    -pidfile "$(hydrogen_native_path "$pidfile")" \
    -monitor "tcp:127.0.0.1:$port,server=on,wait=off" \
    > "$log" 2> "$log.stderr" &
qemu_pid=$!
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-fb: WARNING, QEMU still running" >&2' EXIT

start=$SECONDS
until grep -aq "HYDROGEN_BOOT_OK" "$log"; do
    [ $((SECONDS - start)) -lt "$timeout" ] || fail "no HYDROGEN_BOOT_OK within ${timeout}s"
    kill -0 "$qemu_pid" 2>/dev/null || fail "QEMU exited early"
    sleep 0.5
done

exec 3<> "/dev/tcp/127.0.0.1/$port" || fail "cannot reach the QEMU monitor on port $port"
printf 'screendump %s\n' "$(hydrogen_native_path "$shot")" >&3
for _ in $(seq 1 20); do
    [ -s "$shot" ] && break
    sleep 0.5
done
exec 3>&-
[ -s "$shot" ] || fail "QEMU produced no screendump"
sleep 0.5 # let QEMU finish writing

# PPM (P6): three header lines (magic, "W H", max value), then RGB bytes.
read -r magic < <(head -n 1 "$shot")
read -r width height < <(sed -n 2p "$shot")
[ "$magic" = "P6" ] || fail "screendump is not a binary PPM"
header_len=$(head -n 3 "$shot" | wc -c)

pixel() { # x y -> "r g b"
    od -An -tu1 -v -j $((header_len + ($2 * width + $1) * 3)) -N 3 "$shot" | xargs
}

checks=0
check_pixel() { # name x y "r g b"
    local got
    got="$(pixel "$2" "$3")"
    checks=$((checks + 1))
    [ "$got" = "$4" ] || fail "$1 at ($2,$3) is ($got), expected ($4)"
}

check_pixel "banner bar" 4 4 "0 160 224"
check_pixel "banner bar" $((width - 5)) 30 "0 160 224"
check_pixel "background" $((width - 1)) $((height - 1)) "16 24 32"

# The kernel logs where the text area starts (below the logo) and the glyph
# scale it picked for this screen size; glyph row 3 of the first line must
# hold text pixels.
fbline="$(grep -aoE "\[fb\] [0-9]+x[0-9]+, glyph scale [0-9]+, [0-9]+ columns, text from y=[0-9]+" "$log" | head -n 1)"
[ -n "$fbline" ] || fail "kernel did not log the console geometry"
scale="$(sed -E 's/.*glyph scale ([0-9]+).*/\1/' <<<"$fbline")"
text_top="$(sed -E 's/.*text from y=([0-9]+).*/\1/' <<<"$fbline")"
row_y=$((text_top + 3 * scale))

# The logo is drawn in the accent colour between the bar and the text.
if [ "$text_top" -gt 44 ]; then
    logo_px=$(od -An -tu1 -v -j $((header_len + 44 * width * 3)) -N $(((text_top - 44) * width * 3)) "$shot" \
        | awk '{for(i=1;i<=NF;i++){v[n%3]=$i;n++;if(n%3==0&&v[0]==0&&v[1]==160&&v[2]==224)c++}} END{print c+0}')
    [ "$logo_px" -gt 100 ] || fail "no logo pixels under the banner (found $logo_px)"
    checks=$((checks + 1))
fi
text_bytes=$(od -An -tu1 -v -j $((header_len + row_y * width * 3)) -N $((400 * 3)) "$shot" \
    | xargs -n 3 | grep -c "^230 230 230$" || true)
[ "$text_bytes" -gt 10 ] || fail "no console text pixels on the first log line (found $text_bytes)"

echo "test-fb: PASS (${width}x${height}, $checks pixel checks, $text_bytes text pixels on line 1)"
