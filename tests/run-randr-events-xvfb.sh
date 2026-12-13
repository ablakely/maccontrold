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
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

Xvfb -displayfd 3 -screen 0 1440x900x24 +extension RANDR \
    3>"$tmp/display" >"$tmp/xvfb.log" 2>&1 &
pid=$!
tries=0
while [ ! -s "$tmp/display" ] && [ "$tries" -lt 100 ]; do
    if ! kill -0 "$pid" 2>/dev/null; then
        cat "$tmp/xvfb.log" >&2
        exit 1
    fi
    tries=$((tries + 1))
    sleep 0.02
done
[ -s "$tmp/display" ] || { cat "$tmp/xvfb.log" >&2; exit 1; }
display_number=$(cat "$tmp/display")
DISPLAY=":$display_number" "$test_binary"
printf 'RandR resource-change notifications were delivered in bounded batches while the GLib loop remained responsive\n'
