#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Run under dbus-run-session with a Wayland-enabled GTK 4 build.
set -eu
screen_width=1280
screen_height=800
panel_height=24
width_percent=86
socket_attempts=60
message_attempts=80
poll_seconds=0.1
terminal_lifetime=30
panel=$(realpath "${1:-build/bin/fbpanel4}")
home=$(mktemp -d)
export HOME="$home" XDG_CONFIG_HOME="$home/config" XDG_RUNTIME_DIR="$home/run"
export PULSE_SERVER="unix:$home/pulse" GDK_BACKEND=wayland GSK_RENDERER=cairo GTK_A11Y=none
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1
unset DISPLAY WAYLAND_DISPLAY SWAYSOCK
mkdir -m700 "$XDG_RUNTIME_DIR"
cleanup() {
    status=$?
    if (( status )); then
        tail -40 "$home/panel.log" "$home/sway.log" 2>/dev/null || true
    fi
    for process in "${pid:-}" "${term:-}" "${wm:-}"; do
        if [[ -n "$process" ]]; then
            kill "$process" 2>/dev/null || true
            wait "$process" 2>/dev/null || true
        fi
    done
    rm -rf "$home"
}
trap cleanup EXIT
cat >"$home/sway.conf" <<SWAY
output * mode ${screen_width}x${screen_height}
xwayland disable
SWAY
sway -c "$home/sway.conf" >"$home/sway.log" 2>&1 &
wm=$!
for ((attempt=0; attempt<socket_attempts; attempt++)); do
    for socket in "$XDG_RUNTIME_DIR"/wayland-*; do
        if [[ -S "$socket" ]]; then
            export WAYLAND_DISPLAY=${socket##*/}
            break 2
        fi
    done
    sleep "$poll_seconds"
done
test -n "${WAYLAND_DISPLAY:-}"
G_DEBUG=fatal-warnings WAYLAND_DEBUG=client "$panel" >"$home/panel.log" 2>&1 &
pid=$!
wait_message() {
    for ((attempt=0; attempt<message_attempts; attempt++)); do
        if grep -Fq "$1" "$home/panel.log"; then return; fi
        kill -0 "$pid"
        sleep "$poll_seconds"
    done
    echo "Missing protocol message $1" >&2
    return 1
}
wait_message "set_exclusive_zone($panel_height)"
wait_message "set_size($((screen_width * width_percent / 100)), $panel_height)"
foot --title=fbpanel-test sleep "$terminal_lifetime" >"$home/foot.log" 2>&1 &
term=$!
wait_message '.title("fbpanel-test")'
sed -i 's/edge = bottom/edge = left/' "$XDG_CONFIG_HOME/fbpanel3/default"
kill -USR1 "$pid"
wait_message "set_size($panel_height, $((screen_height * width_percent / 100)))"
kill -USR2 "$pid"
wait "$pid"
pid=
echo 'Wayland layer shell, taskbar and vertical reload passed.'
