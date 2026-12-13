#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "usage: sh tests/run-bus-reconnect-smoke.sh /path/to/maccontrold" >&2
    exit 2
fi
daemon=$1
test -x "$daemon" || { echo "maccontrold is not executable" >&2; exit 2; }
for tool in dbus-daemon gdbus; do
    command -v "$tool" >/dev/null 2>&1 || {
        echo "missing optional reconnect-test tool: $tool" >&2
        exit 77
    }
done

tmp=$(mktemp -d "${TMPDIR:-/tmp}/maccontrold-reconnect.XXXXXX")
bus_pid=
daemon_pid=
cleanup() {
    [ -z "$daemon_pid" ] || kill "$daemon_pid" 2>/dev/null || true
    [ -z "$bus_pid" ] || kill "$bus_pid" 2>/dev/null || true
    [ -z "$daemon_pid" ] || wait "$daemon_pid" 2>/dev/null || true
    [ -z "$bus_pid" ] || wait "$bus_pid" 2>/dev/null || true
    rm -rf "$tmp"
}
trap cleanup EXIT HUP INT TERM

export DBUS_SESSION_BUS_ADDRESS="unix:path=$tmp/bus.sock"
"$daemon" --session-bus >"$tmp/service.log" 2>&1 &
daemon_pid=$!
sleep 1.3
kill -0 "$daemon_pid" 2>/dev/null || {
    cat "$tmp/service.log" >&2
    echo "daemon exited while the bus was absent" >&2
    exit 1
}

start_bus() {
    dbus-daemon --session --address="$DBUS_SESSION_BUS_ADDRESS" \
        --nofork --nopidfile >"$tmp/bus.log" 2>&1 &
    bus_pid=$!
    tries=0
    while [ ! -S "$tmp/bus.sock" ]; do
        kill -0 "$bus_pid" 2>/dev/null || { cat "$tmp/bus.log" >&2; exit 1; }
        tries=$((tries + 1))
        [ "$tries" -lt 100 ] || { echo "private bus socket did not appear" >&2; exit 1; }
        sleep 0.05
    done
}

wait_for_service() {
    tries=0
    while ! gdbus call --session --dest org.maccontrol.Maccontrold1 \
        --object-path /org/maccontrol/Maccontrold1 \
        --method org.maccontrol.Maccontrold1.GetVersion \
        >"$tmp/version" 2>/dev/null; do
        kill -0 "$daemon_pid" 2>/dev/null || { cat "$tmp/service.log" >&2; exit 1; }
        tries=$((tries + 1))
        [ "$tries" -lt 160 ] || { cat "$tmp/service.log" >&2; exit 1; }
        sleep 0.05
    done
    grep -q "'0.1.0', '1'" "$tmp/version" || {
        cat "$tmp/version" >&2
        exit 1
    }
}

start_bus
wait_for_service
kill "$bus_pid"
wait "$bus_pid" 2>/dev/null || true
bus_pid=
sleep 0.2
kill -0 "$daemon_pid" 2>/dev/null || {
    cat "$tmp/service.log" >&2
    echo "daemon exited after bus loss" >&2
    exit 1
}
start_bus
wait_for_service
stress_client() {
    n=0
    while [ "$n" -lt 25 ]; do
        gdbus call --session --dest org.maccontrol.Maccontrold1 \
            --object-path /org/maccontrol/Maccontrold1 \
            --method org.maccontrol.Maccontrold1.GetPlatform >/dev/null
        n=$((n + 1))
    done
}
workers=
worker=0
while [ "$worker" -lt 8 ]; do
    stress_client >"$tmp/traffic-$worker.log" 2>&1 &
    workers="$workers $!"
    worker=$((worker + 1))
done
for worker_pid in $workers; do
    wait "$worker_pid" || {
        echo "concurrent read-only D-Bus traffic failed" >&2
        cat "$tmp"/traffic-*.log >&2
        exit 1
    }
done
kill -TERM "$daemon_pid"
wait "$daemon_pid"
daemon_pid=
echo "startup retry, private bus loss/reconnect, 200 concurrent read-only requests and recovery passed"
