#!/bin/sh
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo "usage: $0 /path/to/maccontrold-session-display-probe [xsettings-validator]" >&2
    exit 2
fi
command -v Xvfb >/dev/null 2>&1 || {
    echo "Xvfb is required for this optional integration test" >&2
    exit 77
}
probe=$1
settings_validator=${2:-}
[ -x "$probe" ] || { echo "probe is not executable: $probe" >&2; exit 2; }
if [ -n "$settings_validator" ] && [ ! -x "$settings_validator" ]; then
    echo "XSETTINGS validator is not executable: $settings_validator" >&2
    exit 2
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/maccontrold-xrandr.XXXXXX")
pid=
display_number=

stop_server() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
        pid=
    fi
    if [ -n "$display_number" ]; then
        tries=0
        while [ -S "/tmp/.X11-unix/X$display_number" ] && [ "$tries" -lt 100 ]; do
            tries=$((tries + 1))
            sleep 0.02
        done
    fi
}
cleanup() {
    stop_server
    rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

start_server() {
    mode=$1
    : >"$tmp/display"
    case "$mode" in
        enabled)
            Xvfb -displayfd 3 -screen 0 1440x900x24 +extension RANDR \
                3>"$tmp/display" >"$tmp/xvfb.log" 2>&1 & ;;
        disabled)
            Xvfb -displayfd 3 -screen 0 1440x900x24 -extension RANDR \
                3>"$tmp/display" >"$tmp/xvfb.log" 2>&1 & ;;
        *) return 2 ;;
    esac
    pid=$!
    tries=0
    while [ ! -s "$tmp/display" ] && [ "$tries" -lt 100 ]; do
        if ! kill -0 "$pid" 2>/dev/null; then
            cat "$tmp/xvfb.log" >&2
            return 1
        fi
        tries=$((tries + 1))
        sleep 0.02
    done
    [ -s "$tmp/display" ] || { cat "$tmp/xvfb.log" >&2; return 1; }
    display_number=$(cat "$tmp/display")
    tries=0
    while [ ! -S "/tmp/.X11-unix/X$display_number" ] && [ "$tries" -lt 100 ]; do
        tries=$((tries + 1))
        sleep 0.02
    done
    [ -S "/tmp/.X11-unix/X$display_number" ] || {
        cat "$tmp/xvfb.log" >&2
        return 1
    }
}

start_server enabled
dead_display=$display_number
DISPLAY=":$display_number" "$probe" >"$tmp/topology.bin"
frame_size=$(od -An -tu4 -N4 "$tmp/topology.bin" | tr -d ' ')
payload_size=$(($(wc -c <"$tmp/topology.bin") - 4))
[ "$frame_size" -gt 0 ] && [ "$frame_size" -eq "$payload_size" ] || {
    echo "RandR probe returned an invalid length frame" >&2
    exit 1
}
printf 'RandR-enabled Xvfb probe returned a %s-byte topology\n' "$frame_size"
if [ -n "$settings_validator" ]; then
    DISPLAY=":$display_number" "$settings_validator"
    printf 'Real probe decoded synthetic GTK scale and Xft values from XSETTINGS\n'
fi
stop_server
display_number=

start_server disabled
set +e
DISPLAY=":$display_number" "$probe" >"$tmp/no-randr.bin" 2>"$tmp/no-randr.err"
result=$?
set -e
[ "$result" -eq 3 ] && grep -q 'RandR extension is unavailable' "$tmp/no-randr.err" || {
    cat "$tmp/no-randr.err" >&2
    echo "RandR-disabled probe did not report the expected provider error" >&2
    exit 1
}
printf 'RandR-disabled Xvfb probe returned its explicit unavailable error\n'
stop_server
display_number=

set +e
DISPLAY=":$dead_display" "$probe" >"$tmp/disconnected.bin" 2>"$tmp/disconnected.err"
result=$?
set -e
[ "$result" -eq 2 ] && grep -q 'unable to connect to the session display' \
    "$tmp/disconnected.err" || {
    cat "$tmp/disconnected.err" >&2
    echo "probe did not report a disconnected X server" >&2
    exit 1
}
printf 'Stopped Xvfb was reported as a disconnected display\n'

start_server enabled
DISPLAY=":$display_number" "$probe" >"$tmp/reconnected.bin"
printf 'Probe recovered after Xvfb restart: %s-byte topology\n' \
    "$(($(wc -c <"$tmp/reconnected.bin") - 4))"
stop_server
display_number=

# Delay the first real screen-resource request so the server can be stopped
# after XOpenDisplay succeeds but while the probe is in flight.  The isolated
# child must fail promptly; it must not wedge its caller on a dead X socket.
command -v cc >/dev/null 2>&1 || {
    echo "cc is required for the in-flight disconnect fixture" >&2
    exit 77
}
command -v timeout >/dev/null 2>&1 || {
    echo "timeout is required for the bounded in-flight disconnect fixture" >&2
    exit 77
}
cc -shared -fPIC -Wall -Wextra -Werror \
    "$(dirname "$0")/xrandr-delay-shim.c" -ldl -o "$tmp/xrandr-delay-shim.so"
preload=$tmp/xrandr-delay-shim.so
asan_runtime=$(ldd "$probe" 2>/dev/null | awk '/libasan\.so/{print $3; exit}')
if [ -n "$asan_runtime" ]; then
    preload=$asan_runtime:$preload
fi
start_server enabled
DISPLAY=":$display_number" LD_PRELOAD="$preload" \
    MACCONTROL_XRANDR_DELAY_MARKER="$tmp/request-started" \
    timeout 3s "$probe" >"$tmp/inflight.bin" 2>"$tmp/inflight.err" &
probe_pid=$!
tries=0
while [ ! -e "$tmp/request-started" ] && [ "$tries" -lt 100 ]; do
    if ! kill -0 "$probe_pid" 2>/dev/null; then
        wait "$probe_pid" || true
        cat "$tmp/inflight.err" >&2
        echo "probe exited before the in-flight request marker" >&2
        exit 1
    fi
    tries=$((tries + 1))
    sleep 0.02
done
[ -e "$tmp/request-started" ] || {
    kill "$probe_pid" 2>/dev/null || true
    wait "$probe_pid" 2>/dev/null || true
    echo "probe did not reach the in-flight XRandR request" >&2
    exit 1
}
stop_server
display_number=
set +e
wait "$probe_pid"
result=$?
set -e
[ "$result" -ne 0 ] || {
    echo "probe unexpectedly succeeded after its X server disappeared" >&2
    exit 1
}
[ "$result" -ne 124 ] || {
    cat "$tmp/inflight.err" >&2
    echo "probe remained blocked until the in-flight request timeout" >&2
    exit 1
}
printf 'Probe failed promptly when Xvfb stopped during an active XRandR request (status %s)\n' \
    "$result"
