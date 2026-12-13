# maccontrold

MacControl's independent Linux platform-management service. It coordinates capability-aware graphics, display, CPU/power, battery, backlight, inventory and diagnostics providers for macctl and MacApplet.

**Status:** the `codex/read-only-service-foundation` branch contains a buildable read-only system service, cached platform inventory, runtime-aware DRM enumeration, optional switcheroo-control launch metadata, bounded UPower battery/AC observations, power-profile status, CPU frequency/EPP and RAPL capability discovery, kernel backlight discovery, standard battery charge-threshold readback, and advisory systemd policy-service diagnostics.

The build-tree `macctl` prototype provides unprivileged `status`, `info`, `gpu`, `power`, `battery`, `display`, `cpu`, and `diagnostics` queries against this service, with schema-versioned JSON via `--json`. `macctl power profile <provider-profile>` is the first provider-owned operation: it calls power-profiles-daemon directly over the user's D-Bus connection, validates the advertised profile name, and confirms the resulting active profile. It does not elevate privileges or route through maccontrold. Provider authorization and distribution policy are left intact; denial and prompt behavior still need qualification across supported versions. The existing `macctl` in macfand retains fan and sensor commands and now includes the matching read-only platform queries. Its `power profile NAME` command delegates directly to the owning power-profiles-daemon provider as the unprivileged caller, validates advertised profiles, permits the provider's interactive authorization policy, and confirms readback. It does not route this mutation through maccontrold. The client and interface mapping are maintained in the [macfand development branch](https://github.com/ablakely/macfand/tree/dev-applesmc-hwmon-safety); the build-tree prototype here remains useful for provider-specific fixture development. Coordinate future package ownership to avoid duplicate installed macctl executables.

## Design

- Native C with GLib/GIO and Meson; system D-Bus service with a versioned API.
- Read-only discovery first; typed, authorized mutations only after provider-specific qualification.
- Prefer existing Linux kernel interfaces, UPower, logind, switcheroo-control and power-profile providers.
- Keep graphical-session operations in an unprivileged per-user backend. Never run XRandR or the applet as root.
- Run on ordinary Linux installations as well as Apple hardware; no dependency on linux-crackbook.
- macfand retains independent cooling policy and hardware ownership.

The API currently exposes version, capability discovery, typed platform identity, a read-only DRM card inventory, optional switcheroo-control launch metadata, explicit unavailable power-provider status, and cached CPU/power observations. CPU throttling counters, when supported, are accumulated kernel readbacks and do not identify present throttling or its cause. DRM identity is read only when `power/runtime_status` reports active or unsupported; suspended cards are listed with `gpu-identity-state=not-read-while-suspended` and no vendor/device reads, while unknown runtime state also suppresses identity reads. Each device includes provider-specific `snapshot-state` and `snapshot-age-usec`. Switcheroo-control is checked asynchronously only when already running, and its `Environment` values describe per-process launch preferences; they never trigger GPU power changes. No render node, GPU temperature, utilization, SMC, or GPU power control is queried. Platform snapshots are read on service startup and refreshed on a five-second main-context timer; platform freshness expires after fifteen seconds. The reader uses bounded DMI, CPU-present, OS release, kernel release, and memory files. Serial numbers are excluded. No temperature or power value is fabricated when a provider is absent.

## Build and isolated development

Dependencies: C compiler, Meson, Ninja, GLib/GIO (>=2.70), and a private D-Bus daemon for tests.

```sh
meson setup build --prefix=/usr
meson compile -C build
meson test -C build --print-errorlogs
```

The test suite starts a private `GTestDBus` and uses a synthetic sysfs/proc root. For a manual user-session smoke test, run `dbus-run-session -- build/maccontrold --session-bus`, then call the read-only methods with `gdbus`. The default runtime mode connects to the system bus. System-bus activation metadata, policy and hardened service files are staged by Meson, but runtime activation and sandbox behavior remain unqualified.

`sh tests/run-session-smoke.sh build/maccontrold` checks duplicate ownership and read-only calls. `sh tests/run-bus-reconnect-smoke.sh build/maccontrold` uses a disposable D-Bus socket to verify startup retry, bus loss, reconnection and API recovery.

Meson also stages a non-root `maccontrold` system user, a read-only system-bus policy, D-Bus activation metadata and a hardened systemd unit. These are packaging artifacts only: they are not enabled or installed on the development host. The current interface has no mutation methods; a future mutation API must add separately reviewed authorization rules before installation.

See [`docs/packaging.md`](docs/packaging.md) for the staged file contract and release blockers. The optional session-display topology validator and libXrandr snapshot helper are build-only; they are not linked into or installed with the privileged service.

The interface XML is in `data/org.maccontrol.Maccontrold1.xml`. No mutation methods are registered. This is a compatibility starting point, not a release-stable contract until provider types and error behavior receive further review.

See [ROADMAP.md](ROADMAP.md), [architecture](docs/architecture.md), [integration contract](docs/maccontrol-integration.md), [MacApplet contract](docs/mac-applet-contract.md), [packaging contract](docs/packaging.md) and [AGENTS.md](AGENTS.md).

## Related projects

- [macfand and current integration contracts](https://github.com/ablakely/macfand/blob/dev-applesmc-hwmon-safety/docs/maccontrol-integration.md)
- [MacControl roadmap](https://github.com/ablakely/macfand/blob/dev-applesmc-hwmon-safety/ROADMAP.md)
- [linux-crackbook](https://github.com/ablakely/linux-crackbook)
- [mac-overview](https://github.com/ablakely/mac-overview)
- [mac-connect](https://github.com/ablakely/mac-connect)

The existing macctl prototype resides in macfand. Coordinate any future relocation and package ownership; do not create competing installations.

License selection is pending owner confirmation. Do not import third-party code before establishing compatible licensing.
