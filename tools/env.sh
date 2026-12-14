# Host environment helpers for Hydrogen build and test scripts.
# Source it; do not execute it. Works in an MSYS2 UCRT64 shell or on Linux.
# Git Bash is refused (see below); on Windows use hmake.cmd.
#
# Overrides (all optional):
#   HYDROGEN_MSYS2_ROOT   MSYS2 install root          (default C:/msys64)
#   HYDROGEN_QEMU_DIR     directory of qemu-system-x86_64
#   HYDROGEN_OVMF_CODE    UEFI firmware code image (x86-64)
#   HYDROGEN_OVMF_VARS    UEFI variable store template

hydrogen_prepend_path() {
    if [ -d "$1" ]; then
        case ":$PATH:" in
            *":$1:"*) ;;
            *) PATH="$1:$PATH" ;;
        esac
    fi
}

hydrogen_is_windows() {
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) return 0 ;;
        *) return 1 ;;
    esac
}

if hydrogen_is_windows; then
    _msys_root="$(cygpath -m "${HYDROGEN_MSYS2_ROOT:-C:/msys64}")"
    # Git Bash and MSYS2 ship different MSYS runtimes. Running MSYS2 tools
    # (make, cp, xorriso) from Git Bash mixes them, and builds then hang for
    # minutes at random. Only the MSYS2 shell itself is supported.
    _root="$(cygpath -m /)"
    if [ "${_root%/}" != "${_msys_root%/}" ]; then
        echo "hydrogen: this shell is not MSYS2 ($(cygpath -m /))." >&2
        echo "hydrogen: use hmake.cmd from cmd/PowerShell, or an MSYS2 UCRT64 shell." >&2
        return 1 2>/dev/null || exit 1
    fi
    hydrogen_prepend_path "/ucrt64/bin"
    hydrogen_prepend_path "$(cygpath -u "${HYDROGEN_QEMU_DIR:-C:/Program Files/qemu}")"
    unset _msys_root _root
elif [ -n "${HYDROGEN_QEMU_DIR:-}" ]; then
    hydrogen_prepend_path "$HYDROGEN_QEMU_DIR"
fi
export PATH

# Path form understood by native tools (QEMU, GDB are Windows programs on Windows).
hydrogen_native_path() {
    if hydrogen_is_windows; then
        cygpath -m "$1"
    else
        printf '%s\n' "$1"
    fi
}

hydrogen_first_existing() {
    for candidate in "$@"; do
        if [ -f "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

hydrogen_qemu_share_dirs() {
    local qemu_bin qemu_dir
    qemu_bin="$(command -v qemu-system-x86_64 || true)"
    [ -n "$qemu_bin" ] || return 0
    qemu_dir="$(dirname "$qemu_bin")"
    printf '%s\n' "$qemu_dir/share" "$qemu_dir/../share/qemu" "/usr/share/qemu"
}

hydrogen_find_ovmf_code() {
    if [ -n "${HYDROGEN_OVMF_CODE:-}" ]; then
        printf '%s\n' "$HYDROGEN_OVMF_CODE"
        return 0
    fi
    local dirs=() d
    while IFS= read -r d; do dirs+=("$d/edk2-x86_64-code.fd"); done < <(hydrogen_qemu_share_dirs)
    hydrogen_first_existing "${dirs[@]}" \
        /usr/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE.fd \
        /usr/share/edk2/x64/OVMF_CODE.4m.fd /usr/share/edk2/ovmf/OVMF_CODE.fd
}

# QEMU ships a single "i386" variable store template; it is the one used with
# the x86-64 firmware as well (same NVRAM layout).
hydrogen_find_ovmf_vars() {
    if [ -n "${HYDROGEN_OVMF_VARS:-}" ]; then
        printf '%s\n' "$HYDROGEN_OVMF_VARS"
        return 0
    fi
    local dirs=() d
    while IFS= read -r d; do dirs+=("$d/edk2-i386-vars.fd"); done < <(hydrogen_qemu_share_dirs)
    hydrogen_first_existing "${dirs[@]}" \
        /usr/share/OVMF/OVMF_VARS_4M.fd /usr/share/OVMF/OVMF_VARS.fd \
        /usr/share/edk2/x64/OVMF_VARS.4m.fd /usr/share/edk2/ovmf/OVMF_VARS.fd
}

# Stop a QEMU started in the background by a test script.
# Usage: hydrogen_stop_qemu <pidfile> <shell-pid>
# On Windows, killing the shell's pid does not always terminate the native
# QEMU process behind it, so QEMU's own pid (written with -pidfile) is used.
# Returns 1 if QEMU is still alive afterwards.
hydrogen_stop_qemu() {
    local pidfile="$1" shell_pid="$2" pid=""
    [ -s "$pidfile" ] && pid="$(tr -d '\r\n ' < "$pidfile")"
    if [ -n "$pid" ]; then
        if hydrogen_is_windows; then
            taskkill //F //PID "$pid" >/dev/null 2>&1 || true
        else
            kill "$pid" 2>/dev/null || true
        fi
    fi
    kill "$shell_pid" 2>/dev/null || true
    wait "$shell_pid" 2>/dev/null || true
    rm -f "$pidfile"
    [ -n "$pid" ] || return 0
    # Termination is asynchronous on Windows: give it up to 3 seconds.
    local tries=0
    while hydrogen_process_alive "$pid"; do
        tries=$((tries + 1))
        [ "$tries" -le 10 ] || return 1
        sleep 0.3
    done
}

hydrogen_process_alive() {
    if hydrogen_is_windows; then
        tasklist //FI "PID eq $1" //NH 2>/dev/null | grep -q "^qemu"
    else
        kill -0 "$1" 2>/dev/null
    fi
}
