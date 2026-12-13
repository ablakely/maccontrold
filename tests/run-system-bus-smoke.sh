#!/bin/sh
set -eu
if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo "usage: sh tests/run-system-bus-smoke.sh /path/to/maccontrold /path/to/maccontrold/source [path/to/macctl]" >&2
    exit 2
fi
daemon=$1
source_root=$2
macctl=${3-}
test -x "$daemon" || { echo "maccontrold is not executable" >&2; exit 2; }
if [ -n "$macctl" ]; then
    test -x "$macctl" || { echo "macctl is not executable" >&2; exit 2; }
    command -v python3 >/dev/null 2>&1 || { echo "missing tool: python3" >&2; exit 77; }
fi
for tool in dbus-daemon gdbus; do
    command -v "$tool" >/dev/null 2>&1 || { echo "missing tool: $tool" >&2; exit 77; }
done
tmp=$(mktemp -d "/tmp/maccontrold-system-bus.XXXXXX")
mkdir -p "$tmp/system.d" "$tmp/services"
cp "$source_root/data/system/org.maccontrol.Maccontrold1.conf" "$tmp/system.d/"
cat >"$tmp/bus.conf" <<EOF
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>system</type>
  <listen>unix:path=$tmp/system_bus_socket</listen>
  <auth>EXTERNAL</auth>
  <servicedir>$tmp/services</servicedir>
  <includedir>$tmp/system.d</includedir>
  <policy context="default">
    <allow user="*"/>
    <allow own="*"/>
    <allow send_destination="*"/>
    <allow send_interface="*"/>
    <allow send_type="method_return"/>
    <allow send_type="error"/>
    <allow send_type="signal"/>
    <allow receive_type="method_call"/>
    <allow receive_type="method_return"/>
    <allow receive_type="error"/>
    <allow receive_type="signal"/>
  </policy>
</busconfig>
EOF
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
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$tmp/system_bus_socket"
start_bus() {
    dbus-daemon --config-file="$tmp/bus.conf" --nofork --nopidfile >"$tmp/bus.log" 2>&1 &
    bus_pid=$!
    tries=0
    while [ ! -S "$tmp/system_bus_socket" ]; do
        kill -0 "$bus_pid" 2>/dev/null || { cat "$tmp/bus.log" >&2; exit 1; }
        tries=$((tries + 1))
        [ "$tries" -lt 100 ] || { echo "private system-bus socket did not appear" >&2; exit 1; }
        sleep 0.05
    done
}
wait_for_api() {
    tries=0
    while ! gdbus call --system --dest org.maccontrol.Maccontrold1 --object-path /org/maccontrol/Maccontrold1 --method org.maccontrol.Maccontrold1.GetVersion >"$tmp/version" 2>/dev/null; do
        kill -0 "$daemon_pid" 2>/dev/null || { cat "$tmp/daemon.log" >&2; exit 1; }
        tries=$((tries + 1))
        [ "$tries" -lt 200 ] || { cat "$tmp/daemon.log" >&2; exit 1; }
        sleep 0.05
    done
    grep -q "'0.1.0', '1'" "$tmp/version" || { cat "$tmp/version" >&2; exit 1; }
}
start_bus
"$daemon" >"$tmp/daemon.log" 2>&1 &
daemon_pid=$!
wait_for_api
gdbus call --system --dest org.maccontrol.Maccontrold1 --object-path /org/maccontrol/Maccontrold1 --method org.maccontrol.Maccontrold1.GetDisplayStatus >/dev/null
gdbus call --system --dest org.maccontrol.Maccontrold1 --object-path /org/maccontrol/Maccontrold1 --method org.maccontrol.Maccontrold1.GetPowerProfileStatus >/dev/null
gdbus call --system --dest org.maccontrol.Maccontrold1 --object-path /org/maccontrol/Maccontrold1 --method org.maccontrol.Maccontrold1.GetPolicyOwnershipStatus >"$tmp/policy-status"
grep -q "known-systemd-units-only" "$tmp/policy-status" || { cat "$tmp/policy-status" >&2; exit 1; }
if [ -n "$macctl" ]; then
    "$macctl" --json status >"$tmp/macctl-status.json"
    python3 - "$tmp/macctl-status.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as stream:
    result = json.load(stream)
assert result["schema-version"] == 1
assert result["results"]["GetVersion"] == ["0.1.0", "1"], result["results"]["GetVersion"]
assert "GetPlatform" in result["results"]
assert "GetPolicyOwnershipStatus" in result["results"]
assert result["results"]["GetPolicyOwnershipStatus"]["provider-state"] in ("fresh", "unavailable", "stale")
PY
fi
kill "$bus_pid"
wait "$bus_pid" 2>/dev/null || true
bus_pid=
sleep 0.2
kill -0 "$daemon_pid" 2>/dev/null || { cat "$tmp/daemon.log" >&2; exit 1; }
start_bus
wait_for_api
kill -TERM "$daemon_pid"
wait "$daemon_pid"
daemon_pid=
echo "disposable system bus, shipped D-Bus policy parsing, API registration, read-only macctl JSON, bus reconnect and shutdown passed"
