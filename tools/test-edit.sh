#!/usr/bin/env bash
# Editor acceptance: open the editor from the desktop bar, change the
# template with the arrows and Backspace, run it with Ctrl+R, break it
# and run again, then read the saved file from the text shell.
#
# Usage: tools/test-edit.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-edit.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4448}"
mkdir -p "$work"
log="$work/edit-serial.log"
pidfile="$work/edit-qemu.pid"
shot="$(dirname "$iso")/hydrogen-edit.ppm"
disk="$work/edit-disk.img"
"$mkfat32" "$disk" 64 >/dev/null

fail() {
    echo "test-edit: FAIL ($1)" >&2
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
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-edit: WARNING, QEMU still running" >&2' EXIT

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
    local f="$(dirname "$iso")/hydrogen-edit-$1.ppm"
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

echo "test-edit:"
waitlog '^\[mouse\] PS/2 mouse on IRQ 12' 5
keys "gui"; mon "sendkey ret 30"
waitlog '^\[gui\] desktop ready'
waitlog '^\[proc\] pid [0-9]+ \(clock\) created'
sleep 1
move_to 770 780 # "Editeur" (button at x = 750)
click
waitlog '^\[edit\] editing /data/programme\.hy$'
sleep 1
snap template
s="${shots[-1]}"
# Editor window at (96, 106); text from y = 132, output pane from y = 536.
check_true "keywords drawn in color" [ "$(count_row "$s" 140 134 400 4fb6f0)" -gt 10 ]
check_true "line numbers in the gutter" [ "$(count_row "$s" 100 134 40 d8e2ec)" -gt 1 ]

# Line 6 is "    pour i de 1 a 3 faire": change 3 into 5.
for k in 1 2 3 4 5; do mon "sendkey down 30"; done
mon "sendkey end 30"
for k in 1 2 3 4 5 6 7; do mon "sendkey backspace 30"; done
keys "5 faire"
sleep 0.5
mon "sendkey ctrl-r 30"
waitlog '^\[edit\] saved /data/programme\.hy \(1[0-9][0-9] bytes\)$'
waitlog '^\[edit\] run finished, status 0$'
sleep 1
snap run
s="${shots[-1]}"
rows=0
for r in 1 2 3 4 5 6; do
    [ "$(count_row "$s" 100 $((556 + r * 12 + 3)) 200 d8e2ec)" -gt 4 ] && rows=$((rows + 1))
done
check_true "output pane shows the 5 lines and the end line ($rows rows)" [ "$rows" -ge 6 ]

# Break line 7 and run again: a compile error, status 1.
mon "sendkey down 30"; mon "sendkey end 30"
keys "x"
mon "sendkey ctrl-r 30"
waitlog '^\[edit\] run finished, status 1$'
sleep 1
snap error

mon "sendkey ctrl-alt-backspace 30"
waitlog '^\[fb\] screen returned to the text console'
waitlog '^\[proc\] pid [0-9]+ \(edit\) exited'
wait_prompts 2
typed=2
type_line "cat /data/programme.hy"
type_line "hy /data/programme.hy"
type_line "exit"
waitlog '^\[init\] shell exited, starting a new one'
sleep 1
exec 3>&-
out="$(tr -d '\r' < "$log")"
check_true "saved file has the edited loop" grep -qE '^    pour i de 1 a 5 faire$' <<<"$out"
check_true "saved file has the broken line" grep -qE '^        ecrire\("Bonjour ", i\)x$' <<<"$out"
check_true "hy reports the error the editor ran into" grep -qE "^/data/programme\.hy: ligne 7, colonne 30 : nom inconnu 'x'$" <<<"$out"
leaks="$(grep -cE '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$' <<<"$out" || true)"
check_true "no leak after the session" [ "$leaks" -ge 2 ]
panics="$(grep -c HYDROGEN_PANIC <<<"$out" || true)"
check "no kernel panic" "$panics" 0
cp "${shots[1]}" "$shot"

if [ "$failures" -ne 0 ]; then
    fail "$failures check(s)"
fi
echo "test-edit: PASS (screenshot: $shot)"
