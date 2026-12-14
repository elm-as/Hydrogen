#!/usr/bin/env bash
# Sound acceptance (ADR 0014): QEMU records the AC'97 output to a WAV
# file while musique plays "Au clair de la lune"; the file must hold the
# tune (first note at C5, 523 Hz) and the kernel must not leak. QEMU may
# resample: the WAV rate is whatever its audio backend uses (44100 Hz).
#
# Usage: tools/test-audio.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-audio.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4450}"
mkdir -p "$work"
log="$work/audio-serial.log"
pidfile="$work/audio-qemu.pid"
shot="$(dirname "$iso")/hydrogen-audio.ppm"
disk="$work/audio-disk.img"
"$mkfat32" "$disk" 64 >/dev/null

fail() {
    echo "test-audio: FAIL ($1)" >&2
    echo "----- serial output -----" >&2
    tr -d '\r' < "$log" | tail -n 40 >&2
    exit 1
}

rm -f "$pidfile" "$shot"
: > "$log"
wav="$work/audio.wav"
rm -f "$wav"
HYDROGEN_AUDIODEV="wav,path=$(hydrogen_native_path "$wav")" HYDROGEN_DISK="$disk" "$here/qemu.sh" "$iso" headless \
    -pidfile "$(hydrogen_native_path "$pidfile")" \
    -monitor "tcp:127.0.0.1:$port,server=on,wait=off" \
    > "$log" 2> "$log.stderr" &
qemu_pid=$!
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-audio: WARNING, QEMU still running" >&2' EXIT

prompts() { grep -ao 'hydrogen\$ ' "$log" | wc -l; }

wait_prompts() { # n: wait until at least n prompts were printed
    local start=$SECONDS
    until [ "$(prompts)" -ge "$1" ]; do
        [ $((SECONDS - start)) -lt "$timeout" ] || fail "prompt $1 never appeared"
        kill -0 "$qemu_pid" 2>/dev/null || fail "QEMU exited early"
        sleep 0.3
    done
}

wait_prompts 1
exec 3<> "/dev/tcp/127.0.0.1/$port" || fail "cannot reach the QEMU monitor"

# Character -> QEMU key (US physical position) for the AZERTY layout.
key_for() {
    local c="$1"
    case "$c" in
        a) echo q ;; z) echo w ;; q) echo a ;; w) echo z ;; m) echo semicolon ;;
        [b-lnoprstuvxy]) echo "$c" ;;
        [A-Z]) echo "shift-$(key_for "$(tr 'A-Z' 'a-z' <<<"$c")")" ;;
        [0-9]) echo "shift-$c" ;;
        ' ') echo spc ;; '/') echo shift-dot ;; '.') echo shift-comma ;;
        '-') echo 6 ;; '_') echo 8 ;; ':') echo dot ;; ',') echo m ;; '!') echo slash ;;
        *) fail "no AZERTY key for '$c'" ;;
    esac
}

typed=1
type_line() { # text: type it, press Enter, wait for the next prompt
    local text="$1" i
    for ((i = 0; i < ${#text}; i++)); do
        printf 'sendkey %s 30\n' "$(key_for "${text:i:1}")" >&3
        sleep 0.04
    done
    printf 'sendkey ret 30\n' >&3
    typed=$((typed + 1))
    wait_prompts "$typed"
}


waitlog() { # regex [timeout]
    local start=$SECONDS
    until tr -d '\r' < "$log" | grep -qE -- "$1"; do
        [ $((SECONDS - start)) -lt "${2:-$timeout}" ] || fail "never saw: $1"
        kill -0 "$qemu_pid" 2>/dev/null || fail "QEMU exited early"
        sleep 0.3
    done
}
failures=0
check_true() { # name command...
    local name="$1"; shift
    if "$@"; then echo "  ok    $name"; else echo "  FAIL  $name"; failures=$((failures + 1)); fi
}

echo "test-audio:"
type_line "musique"
waitlog '^\[musique\] done$' 60
type_line "exit"
waitlog '^\[init\] shell exited, starting a new one'
sleep 1
printf 'quit\n' >&3 # QEMU writes the WAV header when it exits
exec 3>&-
for _ in $(seq 1 50); do kill -0 "$qemu_pid" 2>/dev/null || break; sleep 0.2; done
out="$(tr -d '\r' < "$log")"
check_true "AC'97 found at boot" grep -qE "^\[audio\] AC'97 at I/O" <<<"$out"
leaks="$(grep -cE '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$' <<<"$out" || true)"
check_true "no leak after musique" [ "$leaks" -ge 2 ]
[ -s "$wav" ] || fail "no WAV file recorded"

py="$(command -v python3 || command -v python)"
read -r rate sound first_hz notes <<<"$("$py" -I - "$wav" <<'PY'
import struct, sys
# QEMU only fills in the RIFF sizes when it exits cleanly: read the
# 44-byte header by hand and take everything after it as samples.
data = open(sys.argv[1], 'rb').read()
ch, rate = struct.unpack_from('<HI', data, 22)
raw = data[44:len(data) - len(data) % 4]
left = struct.unpack('<%dh' % (len(raw) // 2), raw)[::ch]
loud = [i for i, v in enumerate(left) if abs(v) > 1000]
if not loud:
    print(rate, 0, 0, 0); sys.exit()
start = loud[0]
# Pitch of the first note: sign changes over 300 ms from its start.
seg = left[start:start + rate * 3 // 10]
crossings = sum(1 for a, b in zip(seg, seg[1:]) if (a < 0) != (b < 0))
hz = round(crossings / 2 / 0.3)
# Notes: runs of sound separated by at least 20 ms of silence.
notes, quiet, inside = 0, 0, False
for v in left[start:]:
    if abs(v) > 1000:
        if not inside:
            notes += 1
        inside, quiet = True, 0
    else:
        quiet += 1
        if quiet > rate // 50:
            inside = False
seconds = round((loud[-1] - loud[0]) / rate, 1)
print(rate, seconds, hz, notes)
PY
)"
echo "  wav: ${rate} Hz, ${sound} s of sound, first note ${first_hz} Hz, ${notes} notes"
check_true "the recording has a sample rate" [ "${rate:-0}" -gt 8000 ]
check_true "first note is C5 (515-531 Hz)" [ "$first_hz" -ge 515 -a "$first_hz" -le 531 ]
check_true "the 11 notes of the tune are there" [ "$notes" = 11 ]
check_true "about 6 s of music" "$py" -I -c "import sys; sys.exit(not 5.0 <= $sound <= 7.0)"

if [ "$failures" -ne 0 ]; then
    fail "$failures check(s)"
fi
echo "test-audio: PASS (recording: $wav)"
