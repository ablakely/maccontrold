#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "usage: $0 /path/to/test-maccontrold-session-randr-events-xvfb" >&2
    exit 2
fi
command -v Xvfb >/dev/null 2>&1 || {
    echo "Xvfb is required for this optional integration test" >&2
    exit 77
}
test_binary=$1
[ -x "$test_binary" ] || { echo "test binary is not executable" >&2; exit 2; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/maccontrold-randr-events.XXXXXX")
server_pid=
test_pid=
cleanup() {
    if [ -n "$test_pid" ]; then
        kill "$test_pid" 2>/dev/null || true
        wait "$test_pid" 2>/dev/null || true
    fi
    if [ -n "$server_pid" ]; then
        kill "$server_pid" 2>/dev/null || true
        wait "$server_pid" 2>/dev/null || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

start_server() {
    : >"$tmp/display"
    Xvfb -displayfd 3 -screen 0 1440x900x24 +extension RANDR \
        3>"$tmp/display" >"$tmp/xvfb.log" 2>&1 &
    server_pid=$!
    tries=0
    while [ ! -s "$tmp/display" ] && [ "$tries" -lt 100 ]; do
        if ! kill -0 "$server_pid" 2>/dev/null; then
            cat "$tmp/xvfb.log" >&2
            exit 1
        fi
        tries=$((tries + 1))
        sleep 0.02
    done
    [ -s "$tmp/display" ] || { cat "$tmp/xvfb.log" >&2; exit 1; }
    display_number=$(cat "$tmp/display")
}

start_server
MC_RANDR_READY_MARKER="$tmp/ready" \
MC_RANDR_DISCONNECTED_MARKER="$tmp/disconnected" \
MC_RANDR_RESTART_DISPLAY_FILE="$tmp/restart-display" \
DISPLAY=":$display_number" "$test_binary" >"$tmp/test.out" 2>"$tmp/test.err" &
test_pid=$!
tries=0
while [ ! -e "$tmp/ready" ] && [ "$tries" -lt 200 ]; do
    if ! kill -0 "$test_pid" 2>/dev/null; then
        wait "$test_pid" || true
        cat "$tmp/test.out" "$tmp/test.err" >&2
        exit 1
    fi
    tries=$((tries + 1))
    sleep 0.02
done
[ -e "$tmp/ready" ] || { echo "event test did not become ready" >&2; exit 1; }
kill "$server_pid"
wait "$server_pid" 2>/dev/null || true
server_pid=
tries=0
while [ ! -e "$tmp/disconnected" ] && [ "$tries" -lt 200 ]; do
    if ! kill -0 "$test_pid" 2>/dev/null; then
        wait "$test_pid" || true
        cat "$tmp/test.out" "$tmp/test.err" >&2
        exit 1
    fi
    tries=$((tries + 1))
    sleep 0.02
done
[ -e "$tmp/disconnected" ] || { echo "watcher did not observe X server loss" >&2; exit 1; }
start_server
printf ':%s\n' "$display_number" >"$tmp/restart-display"
if ! wait "$test_pid"; then
    cat "$tmp/test.out" "$tmp/test.err" >&2
    exit 1
fi
test_pid=
printf 'RandR events were bounded, refreshed through the pipeline, and reconnected after Xvfb restart\n'
