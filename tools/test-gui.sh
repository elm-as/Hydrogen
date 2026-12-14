#!/usr/bin/env bash
# H6 acceptance (ADR 0011): start the desktop with `gui`, then drive it
# with PS/2 mouse and keyboard events from the QEMU monitor. Screenshots
# are checked pixel by pixel. Leaves build/hydrogen-gui.ppm (desktop with
# the terminal open) and build/hydrogen-gui-*.ppm for each step.
#
# Usage: tools/test-gui.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-gui.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4446}"
mkdir -p "$work"
log="$work/gui-serial.log"
pidfile="$work/gui-qemu.pid"
shot="$(dirname "$iso")/hydrogen-gui.ppm"
disk="$work/gui-disk.img"
"$mkfat32" "$disk" 64 >/dev/null

fail() {
    echo "test-gui: FAIL ($1)" >&2
    echo "----- serial output -----" >&2
    tr -d '\r' < "$log" | tail -n 40 >&2
    exit 1
}

rm -f "$pidfile" "$shot"
: > "$log"
HYDROGEN_DISK="$disk" "$here/qemu.sh" "$iso" headless \
    -pidfile "$(hydrogen_native_path "$pidfile")" \
    -monitor "tcp:127.0.0.1:$port,server=on,wait=off" \
    > "$log" 2> "$log.stderr" &
qemu_pid=$!
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-gui: WARNING, QEMU still running" >&2' EXIT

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
    local f="$(dirname "$iso")/hydrogen-gui-$1.ppm"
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

echo "test-gui:"
waitlog '^\[mouse\] PS/2 mouse on IRQ 12' 5
keys "gui"; mon "sendkey ret 30"
waitlog '^\[gui\] desktop ready \(1280x800\)'
waitlog '^\[proc\] pid [0-9]+ \(clock\) created'
sleep 2
snap desktop
s="${shots[-1]}"
check "bar accent line" "$(pix "$s" 600 760)" 2ea8e0
check "mouse cursor drawn at the center" "$(pix "$s" 641 402)" ffffff
check "clock window title bar (focused)" "$(pix "$s" 250 52)" 207ab0
check_true "clock shows its digits" [ "$(count_row "$s" 60 118 280 f7c948)" -gt 10 ]

move_to 210 780 # "Terminal" in the bar
click
waitlog '^\[proc\] pid [0-9]+ \(term\) created'
waitlog '^\[proc\] pid [0-9]+ \(sh\) created'
sleep 1.5
keys "ls /bin"; mon "sendkey ret 30"
sleep 2
snap terminal
s="${shots[-1]}"
check "terminal window focused" "$(pix "$s" 500 82)" 207ab0
check "clock window no longer focused" "$(pix "$s" 250 52)" 4a525e
check_true "shell banner shown in the window" [ "$(count_row "$s" 100 127 200 d8e2ec)" -gt 10 ]
rows_with_text=0
for r in 2 3 4 5 6 7 8 9 10; do
    [ "$(count_row "$s" 100 $((112 + r * 12 + 3)) 300 d8e2ec)" -gt 4 ] && rows_with_text=$((rows_with_text + 1))
done
check_true "ls /bin output appears in the window ($rows_with_text rows)" [ "$rows_with_text" -ge 8 ]
cp "$s" "$shot"

move_to 300 92 # the terminal title bar
mon "mouse_button 1"; sleep 0.2
cx=300 cy=92; move_to 500 192
mon "mouse_button 0"; sleep 0.8
snap dragged
s="${shots[-1]}"
check "dragged terminal title bar at its new place" "$(pix "$s" 700 182)" 207ab0
check "old place shows the desktop again" "$(pix "$s" 300 92)" "$(pix "${shots[0]}" 300 92)"

move_to 300 52 # click the clock title: focus moves to it
click
snap focus
check "clicking the clock focuses it" "$(pix "${shots[-1]}" 250 52)" 207ab0

move_to 936 193 # close button of the terminal
click
waitlog '^\[proc\] pid [0-9]+ \(term\) exited'
waitlog '^\[proc\] pid [0-9]+ \(sh\) exited'
sleep 0.5
snap closed
check "closed terminal is gone" "$(pix "${shots[-1]}" 700 400)" "$(pix "${shots[0]}" 700 400)"

# Paint: draw a red stroke, save it to /data.
move_to 514 780 # "Dessin"
click
waitlog '^\[proc\] pid [0-9]+ \(paint\) created'
sleep 1.5
move_to 300 300 # paint window at (132, 136), canvas from y = 176
mon "mouse_button 1"; sleep 0.2
move_to 500 350
mon "mouse_button 0"; sleep 0.3
move_to 482 156 # "Enregistrer"
click
waitlog '^\[paint\] save /data/dessin\.himg: 0$'
snap paint
# The cursor moved in steps of (100, 50) then (100, 0): the stroke goes
# through (350, 325) and (450, 350).
check "paint drew the red stroke" "$(pix "${shots[-1]}" 350 325)" e04f4f
check "paint stroke, second segment" "$(pix "${shots[-1]}" 450 350)" e04f4f

# Viewer: the Apollo 17 photo, pixel for pixel.
move_to 642 780 # "Images"
click
waitlog '^\[viewer\] /usr/share/images/terre\.himg: 500x500, 1 frame\(s\)$'
sleep 1.5
snap viewer
img="$(dirname "$iso")/assets/terre.himg"
expect="$(od -An -tx1 -j $((24 + (250 * 500 + 250) * 4)) -N3 "$img" | awk '{print $3 $2 $1}')"
check "viewer shows the photo (center pixel)" "$(pix "${shots[-1]}" 418 416)" "$expect"
expect="$(od -An -tx1 -j $((24 + (100 * 500 + 400) * 4)) -N3 "$img" | awk '{print $3 $2 $1}')"
check "viewer shows the photo (second pixel)" "$(pix "${shots[-1]}" 568 266)" "$expect"

mon "sendkey ctrl-alt-backspace 30"
waitlog '^\[gui\] leaving the desktop'
waitlog '^\[fb\] screen returned to the text console'
waitlog '^\[proc\] pid [0-9]+ \(clock\) exited'
waitlog '^\[proc\] pid [0-9]+ \(paint\) exited'
waitlog '^\[proc\] pid [0-9]+ \(viewer\) exited'
sleep 1
typed=1
type_line "exit"
waitlog '^\[init\] shell exited, starting a new one'
sleep 1
exec 3>&-
out="$(tr -d '\r' < "$log")"
leaks="$(grep -cE '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$' <<<"$out" || true)"
check_true "no leak after the desktop session" [ "$leaks" -ge 2 ]
panics="$(grep -c HYDROGEN_PANIC <<<"$out" || true)"
check "no kernel panic" "$panics" 0

if [ "$failures" -ne 0 ]; then
    fail "$failures check(s)"
fi
echo "test-gui: PASS (screenshot: $shot)"
