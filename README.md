# maccontrold

MacControl's independent Linux platform-management service. It coordinates capability-aware graphics, display, CPU/power, battery, backlight, inventory and diagnostics providers for macctl and MacApplet.

**Status:** documentation bootstrap; no daemon, executable, service installation or hardware control is implemented yet.

## Design

- Native C with GLib/GIO and Meson; system D-Bus service with a versioned API.
- Read-only discovery first; typed, authorized mutations only after provider-specific qualification.
- Prefer existing Linux kernel interfaces, UPower, logind, switcheroo-control and power-profile providers.
- Keep graphical-session operations in an unprivileged per-user backend. Never run XRandR or the applet as root.
- Run on ordinary Linux installations as well as Apple hardware; no dependency on linux-crackbook.
- macfand retains independent cooling policy and hardware ownership.

See [ROADMAP.md](ROADMAP.md), [architecture](docs/architecture.md) and [AGENTS.md](AGENTS.md).

## Related projects

- [macfand and current integration contracts](https://github.com/ablakely/macfand/blob/dev-applesmc-hwmon-safety/docs/maccontrol-integration.md)
- [MacControl roadmap](https://github.com/ablakely/macfand/blob/dev-applesmc-hwmon-safety/ROADMAP.md)
- [linux-crackbook](https://github.com/ablakely/linux-crackbook)
- [mac-overview](https://github.com/ablakely/mac-overview)
- [mac-connect](https://github.com/ablakely/mac-connect)

The existing macctl prototype resides in macfand. Coordinate any future relocation and package ownership; do not create competing installations.

License selection is pending owner confirmation. Do not import third-party code before establishing compatible licensing.
