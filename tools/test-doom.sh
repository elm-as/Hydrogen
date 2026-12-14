#!/usr/bin/env bash
# H8 acceptance (ADR 0013): start DOOM from the desktop bar, see its
# title screen, start a new game, move, quit through the menu, and check
# that nothing leaked.
#
# Usage: tools/test-doom.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-doom.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4449}"
mkdir -p "$work"
log="$work/doom-serial.log"
pidfile="$work/doom-qemu.pid"
shot="$(dirname "$iso")/hydrogen-doom.ppm"
disk="$work/doom-disk.img"
"$mkfat32" "$disk" 64 >/dev/null

fail() {
    echo "test-doom: FAIL ($1)" >&2
    echo "----- serial output -----" >&2
    tr -d '\r' < "$log" | tail -n 40 >&2
    exit 1
}

rm -f "$pidfile" "$shot"
: > "$log"
wav="$work/doom.wav"
rm -f "$wav"
HYDROGEN_AUDIODEV="wav,path=$(hydrogen_native_path "$wav")" HYDROGEN_DISK="$disk" "$here/qemu.sh" "$iso" headless \
    -pidfile "$(hydrogen_native_path "$pidfile")" \
    -monitor "tcp:127.0.0.1:$port,server=on,wait=off" \
    > "$log" 2> "$log.stderr" &
qemu_pid=$!
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-doom: WARNING, QEMU still running" >&2' EXIT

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


waitlog() { # regex [timeout]: wait until the serial log matches
    local start=$SECONDS
    until tr -d '\r' < "$log" | grep -qE -- "$1"; do
        [ $((SECONDS - start)) -lt "${2:-$timeout}" ] || fail "never saw: $1"
        kill -0 "$qemu_pid" 2>/dev/null || fail "QEMU exited early"
        sleep 0.3
    done
}
mon() { printf '%s\n' "$*" >&3; sleep 0.05; }
keys() { local t="$1" i; for ((i = 0; i < ${#t}; i++)); do mon "sendkey $(key_for "${t:i:1}") 30"; done; }

cx=640 cy=400 # the compositor starts the cursor in the middle
move_to() { # x y: relative moves in small steps (PS/2 packets carry +-255)
    local dx=$(($1 - cx)) dy=$(($2 - cy)) sx sy
    while [ "$dx" -ne 0 ] || [ "$dy" -ne 0 ]; do
        sx=$dx; [ "$sx" -gt 100 ] && sx=100; [ "$sx" -lt -100 ] && sx=-100
        sy=$dy; [ "$sy" -gt 100 ] && sy=100; [ "$sy" -lt -100 ] && sy=-100
        mon "mouse_move $sx $sy"
        dx=$((dx - sx)); dy=$((dy - sy))
    done
    cx=$1 cy=$2
    sleep 0.3
}
click() { mon "mouse_button 1"; sleep 0.2; mon "mouse_button 0"; sleep 0.3; }

shots=()
snap() { # name
    local f="$(dirname "$iso")/hydrogen-doom-$1.ppm"
    rm -f "$f"
    mon "screendump $(hydrogen_native_path "$f")"
    local start=$SECONDS
    until [ -s "$f" ] && [ "$(stat -c %s "$f")" -ge $((1280 * 800 * 3)) ]; do
        [ $((SECONDS - start)) -lt 20 ] || fail "no screendump $1"
        sleep 0.3
    done
    sleep 0.3
    shots+=("$f")
}
# Pixel (x, y) of a 1280x800 PPM as rrggbb. The header ("P6\n1280 800\n255\n") is 16 bytes.
pix() { od -An -tx1 -j $((16 + ($3 * 1280 + $2) * 3)) -N3 "$1" | tr -d ' \n'; }
# How many pixels of color c are on row y between x0 and x0+n.
count_row() { od -An -v -tx1 -w3 -j $((16 + ($3 * 1280 + $2) * 3)) -N $(($4 * 3)) "$1" | tr -d ' ' | grep -c "^$5$" || true; }

failures=0
check() { # name actual expected
    if [ "$2" = "$3" ]; then echo "  ok    $1"; else echo "  FAIL  $1 (got $2, expected $3)"; failures=$((failures + 1)); fi
}
check_true() { # name command...
    local name="$1"; shift
    if "$@"; then echo "  ok    $name"; else echo "  FAIL  $name"; failures=$((failures + 1)); fi
}

echo "test-doom:"
waitlog '^\[mouse\] PS/2 mouse on IRQ 12' 5
keys "gui"; mon "sendkey ret 30"
waitlog '^\[gui\] desktop ready'
waitlog '^\[proc\] pid [0-9]+ \(clock\) created'
sleep 1
move_to 930 780 # "DOOM" (button at x = 894)
click
waitlog '^\[doom\] starting$'
waitlog '^\[doom\] ready$' 120
waitlog '^\[doom\] frame 1$' 60
sleep 3
snap title
title="${shots[-1]}"
# DOOM window at (96, 106), 640x400 picture.
py="$(command -v python3 || command -v python)"
differ() { # a.ppm b.ppm: percentage of the DOOM picture that changed
    "$py" -I - "$1" "$2" <<'PY'
import sys
def load(p):
    d = open(p, 'rb').read()
    parts = d.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return w, parts[3]
w, a = load(sys.argv[1])
_, b = load(sys.argv[2])
changed = total = 0
for y in range(106, 506, 2):
    for x in range(96, 736, 2):
        i = (y * w + x) * 3
        total += 1
        changed += a[i:i + 3] != b[i:i + 3]
print(changed * 100 // total)
PY
}
check_true "title screen drawn (red Freedoom art)" [ "$(count_row "$title" 300 200 300 '[5-9a-f][0-9a-f]0[0-9a-f]0[0-9a-f]')" -gt 20 ]

# Any key opens the menu; Enter on New Game, the episode, the skill.
for k in 1 2 3 4; do mon "sendkey ret 100"; sleep 1.5; done
sleep 3
snap level
level="${shots[-1]}"
pct="$(differ "$title" "$level")"
check_true "a new game replaced the title screen ($pct% changed)" [ "$pct" -gt 50 ]

# Walk forward and turn.
mon "sendkey up 1500"; sleep 2
mon "sendkey left 800"; sleep 1.5
mon "sendkey ctrl 300"; sleep 1 # fire: the pistol makes a sound
snap moved
moved="${shots[-1]}"
pct="$(differ "$level" "$moved")"
check_true "the player moved ($pct% of the view changed)" [ "$pct" -gt 20 ]

# Quit through the menu: Escape, Up (wraps to Quit Game), Enter, y.
mon "sendkey esc 100"; sleep 1
mon "sendkey up 100"; sleep 0.7
mon "sendkey ret 100"; sleep 1
mon "sendkey y 100"
waitlog '^\[proc\] pid [0-9]+ \(doom\) exited with status 0$' 60
sleep 1.5
snap after
after="${shots[-1]}"
pct="$(differ "$title" "$after")"
check_true "the DOOM window is gone ($pct% of its area changed)" [ "$pct" -gt 50 ]

mon "sendkey ctrl-alt-backspace 30"
waitlog '^\[fb\] screen returned to the text console'
waitlog '^\[proc\] pid [0-9]+ \(gui\) exited'
wait_prompts 2
type_line "ls /data"
type_line "exit"
waitlog '^\[init\] shell exited, starting a new one'
sleep 1
exec 3>&-
out="$(tr -d '\r' < "$log")"
check_true "DOOM made its save directory on the disk" grep -qE '^\.savegame/$' <<<"$out"
check_true "DOOM sound effects on" grep -qE '^\[doom\] sound effects on' <<<"$out"
py="$(command -v python3 || command -v python)"
loud="$("$py" -I - "$wav" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()[44:]
d = d[:len(d) - len(d) % 2]
s = struct.unpack('<%dh' % (len(d) // 2), d)
print(sum(1 for v in s if abs(v) > 2000))
PY
)"
check_true "the game made sounds ($loud loud samples recorded)" [ "${loud:-0}" -gt 10000 ]
check_true "DOOM loaded Freedoom" grep -qE '^ adding /usr/share/doom/freedoom1\.wad$' <<<"$out"
leaks="$(grep -cE '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$' <<<"$out" || true)"
check_true "no leak after the session" [ "$leaks" -ge 2 ]
panics="$(grep -c HYDROGEN_PANIC <<<"$out" || true)"
check "no kernel panic" "$panics" 0
cp "$moved" "$shot"

if [ "$failures" -ne 0 ]; then
    fail "$failures check(s)"
fi
echo "test-doom: PASS (screenshot: $shot)"
