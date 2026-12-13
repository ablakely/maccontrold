# Packaging and installation contract

## Current staged payload

Meson installs the system service artifacts under the configured standard
prefix. The project defaults to `/usr` so a fresh package build cannot
accidentally stage into `/usr/local`. The current payload is:

- `/usr/bin/maccontrold`
- `/usr/share/dbus-1/interfaces/org.maccontrol.Maccontrold1.xml`
- `/usr/share/dbus-1/system-services/org.maccontrol.Maccontrold1.service`
- `/usr/share/dbus-1/system.d/org.maccontrol.Maccontrold1.conf`
- `/usr/lib/systemd/system/maccontrold.service`
- `/usr/lib/sysusers.d/maccontrold.conf`

The `macctl` prototype, per-session daemon, XRandR probe helper, and their user
unit are build-tree/specification artifacts and are not installed. In
particular, optional libXrandr, libsystemd, and xcb-randr dependencies are not
needed by the system daemon or its package. The future session package must
install the daemon as an unprivileged user process, the Xlib probe under
`/usr/libexec`, and the user unit only after Xvfb and active-session
qualification. Package builds must use `DESTDIR`; development qualification
must not install or enable either service on the host.

## Privilege and activation boundary

The D-Bus system policy permits ownership only to the dedicated `maccontrold`
account and permits default-context clients to send requests to the service.
The current API is read-only. The systemd unit runs as that account and applies
filesystem, device, kernel and capability restrictions. The sysusers file
creates the account/group during package installation. Packages must not enable
the unit automatically. Administrators opt in with systemd after reviewing the
installed API and provider access on their distribution.

No Polkit policy is installed because there are no mutation methods. A future
privileged mutation requires typed validation and a separately reviewed
authorization policy before any package exposes it. The service currently runs
as an unprivileged account with protected kernel tunables; a Polkit approval
alone cannot grant it write access. See [mutation-authorization.md](mutation-authorization.md)
for the caller identity, stable error, provider boundary, and narrow broker
requirements.

## Staging checks

From a configured Meson build directory, stage without touching the host:

```sh
DESTDIR=/tmp/maccontrold-stage meson install -C /tmp/maccontrold-build
find /tmp/maccontrold-stage -type f -printf '%P\n' | sort
xmllint --noout \
  /tmp/maccontrold-stage/usr/share/dbus-1/interfaces/org.maccontrol.Maccontrold1.xml \
  /tmp/maccontrold-stage/usr/share/dbus-1/system.d/org.maccontrol.Maccontrold1.conf
```

The staged systemd unit can be checked with
`systemd-analyze verify --root=...`; isolated roots need a temporary valid
`dbus.service` and `dbus.socket` dependency stub for the checker. Remove those
stubs after validation. Do not run the staged binary as a physical system
service during ordinary build qualification.

## Release blockers

- The repository has no confirmed license yet. Do not publish distributable
  packages until the owner selects and records the license.
- Arch package metadata, upgrade/removal tests in an isolated root, Debian
  packaging, and package signing remain unfinished.
- The session-display XRandR helper is not part of the install payload and is
  not yet a service. Its Xvfb qualification remains outstanding.
