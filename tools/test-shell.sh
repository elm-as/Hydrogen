#!/usr/bin/env bash
# H5 acceptance (ADR 0010): drive the shell with real PS/2 key presses.
# Commands are typed through the QEMU monitor (`sendkey`), translated for
# the kernel's default French AZERTY layout, so the keyboard driver, the
# layout, the line discipline, spawn/wait and the utilities are all
# exercised. Ends with a screenshot of the console (build/hydrogen-shell.ppm).
#
# Usage: tools/test-shell.sh <iso> <mkfat32> <work-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=env.sh
. "$here/env.sh"

iso="${1:?usage: test-shell.sh <iso> <mkfat32> <work-dir>}"
mkfat32="${2:?}"
work="${3:?}"
timeout="${HYDROGEN_BOOT_TIMEOUT:-120}"
port="${HYDROGEN_MONITOR_PORT:-4445}"
mkdir -p "$work"
log="$work/shell-serial.log"
pidfile="$work/shell-qemu.pid"
shot="$(dirname "$iso")/hydrogen-shell.ppm"
disk="$work/shell-disk.img"
"$mkfat32" "$disk" 64 >/dev/null

fail() {
    echo "test-shell: FAIL ($1)" >&2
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
trap 'hydrogen_stop_qemu "$pidfile" "$qemu_pid" || echo "test-shell: WARNING, QEMU still running" >&2' EXIT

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

type_line "help"
# A typo corrected with Backspace.
for k in u n q semicolon x backspace e; do # 'una' + 'mx', then fix to 'uname'
    printf 'sendkey %s 30\n' "$k" >&3
    sleep 0.04
done
printf 'sendkey ret 30\n' >&3
typed=$((typed + 1))
wait_prompts "$typed"
type_line "echo AZERTY azerty qsdfgm wxcvbn 0123456789 /-_.:,!"
type_line "ls /bin"
type_line "cat /etc/motd"
type_line "mkdir /data/notes"
type_line "write /data/notes/todo.txt bonjour le monde"
type_line "cat /data/notes/todo.txt"
type_line "ls /data/notes"
type_line "rm /data/notes/todo.txt"
type_line "rm /data/notes"
type_line "ls /data"
type_line "nope"
type_line "badptr"
type_line "true 3"
type_line "exit"
printf 'screendump %s\n' "$(hydrogen_native_path "$shot")" >&3
sleep 1.5
exec 3>&-

out="$(tr -d '\r' < "$log" | sed 's/\x1b\[[0-9;?=]*[A-Za-z]//g')"
failures=0
check() {
    if grep -qE -- "$2" <<<"$out"; then
        echo "  ok    $1"
    else
        echo "  FAIL  $1"
        failures=$((failures + 1))
    fi
}
check_not() {
    if grep -qE -- "$2" <<<"$out"; then
        echo "  FAIL  $1"
        failures=$((failures + 1))
    else
        echo "  ok    $1"
    fi
}

echo "test-shell:"
check "keyboard driver up with AZERTY" '^\[kbd\] PS/2 keyboard on IRQ 1, layout fr \(AZERTY\)'
check "help lists the commands" '^Commandes : help, echo, exit'
check "backspace corrected the typo (uname ran)" '^Hydrogen [0-9]+\.[0-9]+\.[0-9]+-h[0-9]+ x86_64'
check "AZERTY letters, digits and punctuation typed exactly" '^AZERTY azerty qsdfgm wxcvbn 0123456789 /-_\.:,!$'
check "ls /bin lists programs" '^spawntest$'
check "cat /etc/motd" '^Welcome to Hydrogen\.$'
check "write then cat a file on /data" '^bonjour le monde$'
check "ls shows the new file" '^todo\.txt$'
check "unknown command reported" '^sh: not found: nope$'
check "faulting program reported, shell alive" '^sh: badptr exited with status 142$'
check "exit status reported" '^sh: true exited with status 3$'
check "exit ends the shell, init restarts it" '^\[init\] shell exited, starting a new one$'
check "no leak after the whole session" '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$'
leak_lines="$(grep -cE '^\[proc\] only init left; leaked 0 frames, 0 heap bytes$' <<<"$out" || true)"
if [ "$leak_lines" -ge 2 ]; then echo "  ok    leak check ran again after the session"; else echo "  FAIL  leak check ran again after the session"; failures=$((failures + 1)); fi
check_not "no kernel panic" 'HYDROGEN_PANIC'
check_not "ls /data no longer shows notes" '^notes/$'

if [ "$failures" -ne 0 ]; then
    fail "$failures check(s)"
fi
echo "test-shell: PASS (screenshot: $shot)"
