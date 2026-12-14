#!/usr/bin/env bash
# H7 acceptance (ADR 0012): type `hy` commands on the PS/2 keyboard and
# check what the Hydrogen language programs print: the examples, input
# read with lire(), a compile error, a runtime error, and no leak after.
#
# Usage: tools/test-lang.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-lang.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4447}"
mkdir -p "$work"
log="$work/lang-serial.log"
pidfile="$work/lang-qemu.pid"
shot="$(dirname "$iso")/hydrogen-lang.ppm"
disk="$work/lang-disk.img"
"$mkfat32" "$disk" 64 >/dev/null

fail() {
    echo "test-lang: FAIL ($1)" >&2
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
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-lang: WARNING, QEMU still running" >&2' EXIT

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

type_keys() { local t="$1" i; for ((i = 0; i < ${#t}; i++)); do printf 'sendkey %s 30\n' "$(key_for "${t:i:1}")" >&3; sleep 0.04; done; printf 'sendkey ret 30\n' >&3; }
wait_line() { # regex
    local start=$SECONDS
    until tr -d '\r' < "$log" | grep -qE -- "$1"; do
        [ $((SECONDS - start)) -lt "$timeout" ] || fail "never saw: $1"
        sleep 0.3
    done
}

type_line "hy /usr/share/exemples/bonjour.hy"
type_line "hy /usr/share/exemples/factorielle.hy"
type_line "hy /usr/share/exemples/fizzbuzz.hy"
type_line "hy /usr/share/exemples/tri.hy"
# The guessing game reads three lines with lire().
type_keys "hy /usr/share/exemples/mystere.hy"
wait_line '^Devinez le nombre \(entre 1 et 100\) :$'
type_keys "50"; wait_line '^Plus petit !$'
type_keys "25"; wait_line '^Plus grand !$'
type_keys "42"
typed=$((typed + 1)); wait_prompts "$typed"
type_line "hy /usr/share/exemples/erreur.hy"
type_line "hy /usr/share/exemples/division.hy"
type_line "hy /nulle/part.hy"
type_line "exit"
wait_line '^\[init\] shell exited, starting a new one$'
sleep 1
printf 'screendump %s\n' "$(hydrogen_native_path "$shot")" >&3
sleep 1.5
exec 3>&-

out="$(tr -d '\r' < "$log" | sed 's/\x1b\[[0-9;?=]*[A-Za-z]//g')"
failures=0
check() {
    if grep -qE -- "$2" <<<"$out"; then echo "  ok    $1"; else echo "  FAIL  $1"; failures=$((failures + 1)); fi
}
echo "test-lang:"
check "bonjour" '^Bonjour depuis Hydrogen !$'
check "factorielle: first line" '^1! = 1$'
check "factorielle: recursion up to 10" '^10! = 3628800$'
check "fizzbuzz" '^FizzBuzz$'
fb="$(grep -v "^\[" <<<"$out" | grep -A15 -m1 '^hydrogen\$ hy /usr/share/exemples/fizzbuzz.hy' | tail -n 15 | tr '\n' ' ')"
if [ "$fb" = "1 2 Fizz 4 Buzz Fizz 7 8 Fizz Buzz 11 Fizz 13 14 FizzBuzz " ]; then echo "  ok    fizzbuzz: all 15 lines in order"; else echo "  FAIL  fizzbuzz: all 15 lines in order ($fb)"; failures=$((failures + 1)); fi
check "tri: smallest first" '^t\[1\] = -3$'
check "tri: largest last" '^t\[8\] = 100$'
check "mystere: read three lines, counted the tries" '^Bravo, trouve en 3 coups\.$'
check "compile error in French with line and column" "^/usr/share/exemples/erreur\.hy: ligne 7, colonne 12 : nom inconnu 'totl'$"
check "compile error gives status 1" '^sh: hy exited with status 1$'
check "runtime error after the output before it" '^avant la division$'
check "runtime error in French with the line" '^erreur ligne 9 : division par zero$'
check "missing file reported" "^hy : impossible d'ouvrir /nulle/part\.hy"
check "no leak after the session" '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$'
leaks="$(grep -cE '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$' <<<"$out" || true)"
if [ "$leaks" -ge 2 ]; then echo "  ok    leak check ran again after the session"; else echo "  FAIL  leak check ran again after the session"; failures=$((failures + 1)); fi
if grep -q HYDROGEN_PANIC <<<"$out"; then echo "  FAIL  no kernel panic"; failures=$((failures + 1)); else echo "  ok    no kernel panic"; fi

if [ "$failures" -ne 0 ]; then
    fail "$failures check(s)"
fi
echo "test-lang: PASS (screenshot: $shot)"
