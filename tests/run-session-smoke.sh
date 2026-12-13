#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "usage: sh tests/run-session-smoke.sh /path/to/maccontrold" >&2
    exit 2
fi
daemon=$1
test -x "$daemon" || { echo "maccontrold is not executable" >&2; exit 2; }
for tool in dbus-run-session gdbus; do
    command -v "$tool" >/dev/null 2>&1 || {
        echo "missing optional smoke-test tool: $tool" >&2
        exit 77
    }
done
if [ "${MACCONTROLD_PRIVATE_BUS:-}" != "1" ]; then
    exec dbus-run-session -- env MACCONTROLD_PRIVATE_BUS=1 sh "$0" "$daemon"
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/maccontrold-session.XXXXXX")
first_pid=
second_pid=
cleanup() {
    [ -z "$second_pid" ] || kill "$second_pid" 2>/dev/null || true
    [ -z "$first_pid" ] || kill "$first_pid" 2>/dev/null || true
    [ -z "$second_pid" ] || wait "$second_pid" 2>/dev/null || true
    [ -z "$first_pid" ] || wait "$first_pid" 2>/dev/null || true
    rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

"$daemon" --session-bus >"$tmp/first.log" 2>&1 &
first_pid=$!
tries=0
until gdbus call --session --dest org.maccontrol.Maccontrold1 \
    --object-path /org/maccontrol/Maccontrold1 \
    --method org.maccontrol.Maccontrold1.GetVersion \
    >"$tmp/version" 2>/dev/null; do
    kill -0 "$first_pid" 2>/dev/null || {
        cat "$tmp/first.log" >&2
        exit 1
    }
    tries=$((tries + 1))
    [ "$tries" -lt 100 ] || { echo "service name did not become available" >&2; exit 1; }
    sleep 0.05
done
grep -q "'0.1.0', '1'" "$tmp/version" || {
    echo "unexpected GetVersion reply" >&2
    cat "$tmp/version" >&2
    exit 1
}

"$daemon" --session-bus >"$tmp/second.log" 2>&1 &
second_pid=$!
set +e
wait "$second_pid"
second_status=$?
set -e
second_pid=
[ "$second_status" -eq 1 ] || {
    echo "duplicate owner returned status $second_status, expected 1" >&2
    cat "$tmp/second.log" >&2
    exit 1
}

gdbus call --session --dest org.maccontrol.Maccontrold1 \
    --object-path /org/maccontrol/Maccontrold1 \
    --method org.maccontrol.Maccontrold1.GetCapabilities
gdbus call --session --dest org.maccontrol.Maccontrold1 \
    --object-path /org/maccontrol/Maccontrold1 \
    --method org.maccontrol.Maccontrold1.GetPlatform
kill -TERM "$first_pid"
wait "$first_pid"
first_pid=
echo "session-bus registration, duplicate ownership, read-only calls and SIGTERM cleanup passed"
