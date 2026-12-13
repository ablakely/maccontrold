# MacControl integration contract

## Components and ownership

| Component | Owns | Integration boundary |
|---|---|---|
| macfand | Apple fan control, thermal policy and thermal history | Independent system service at `org.maccontrol.Macfand1`; optional clients use its validated API. It remains functional without this daemon or D-Bus clients. |
| maccontrold | Platform inventory and qualified graphics, power, battery and device policy | System service at `org.maccontrol.Maccontrold1`; capability discovery and typed observations precede any future mutation. |
| macctl | Unprivileged command line and cross-service status composition | Talks to each service independently; presents partial availability and schema-versioned JSON. |
| mac-applet | GTK preferences and status UI | Separate user application; uses owner service APIs and never writes privileged files directly. |
| mac-overview | i3 workspace overview and X11 previews | Separate unprivileged session application; i3 IPC for layout and XComposite/XDamage only through cooperating preview sources. It does not depend on maccontrold's RandR provider. |
| linux-crackbook | Optional Apple-specific kernel compatibility | Separate kernel project. No ordinary MacControl component may require it. |
| mac-connect | Device connectivity and logical/remote display transport | Remains separate; maccontrold may report exposed display capabilities without owning its transport. |

## Compatibility rules

- Bus names, interface names and object paths are versioned. API major versions are explicit. Additive fields and capability IDs are compatible within a major; incompatible signatures require a new major interface.
- Clients discover support from runtime capabilities and provider availability, never from Apple model names or kernel release alone.
- Every observation has an explicit availability/validity state and monotonic sample age. Missing data is not zero and stale data is not presented as current.
- Each service owns and validates mutations within its domain. Clients cannot write sysfs, SMC, PCI power state or arbitrary paths.
- A missing, restarted or disconnected service only affects its own portion of a composed status response. macfand cooling cannot depend on maccontrold, a GUI, macctl, system-bus availability or the custom kernel.
- System hardware policy belongs in a least-privilege system service. X11, i3, GTK and other logged-in-session operations stay within the user's session.
- Stable machine-readable output includes a client schema version separately from each service API version.
- Display UI treats RandR physical dimensions and geometry-derived DPI as reported estimates. `global-xft-dpi` is the global X resource value and may be overridden by an application. Toolkit scale, compositor behavior and app-level resampling are separate observations; none is inferred from another or automatically modified.

## macfand and maccontrold APIs

macfand API v1 identifies `org.maccontrol.Macfand1` at `/org/maccontrol/Macfand1`. Its read-only calls expose daemon version, capabilities, status, fans, sensors, sensor groups, history and cooling profiles. Profile selection and reload requests are bounded and authorized by macfand. Fan requested targets and observed RPM remain separate. D-Bus clients read cached observations; a client disconnect has no effect on control. See macfand's [D-Bus contract](https://github.com/ablakely/macfand/blob/dev-applesmc-hwmon-safety/docs/dbus-interface.md).

maccontrold API v1 identifies `org.maccontrol.Maccontrold1` at `/org/maccontrol/Maccontrold1`. Its read-only methods include `GetVersion`, `GetCapabilities`, `GetPlatform`, `GetGraphicsDevices`, `GetPowerStatus`, `GetDisplayStatus`, `GetPowerProfileStatus`, `GetCpuPowerStatus`, and `GetPolicyOwnershipStatus`. `GetGraphicsDevices` can include separate `drm:cardN` and `switcheroo:N` entries. Switcheroo entries use `provider`, `gpu-name`, `is-default` and `launch-environment` (`a(ss)`); every entry includes `snapshot-state` and `snapshot-age-usec`. The `graphics.switcheroo-launch-metadata` capability indicates that fresh launch preferences are available; it does not claim a process launcher or GPU power policy is implemented. DRM inventory is independent of switcheroo-control metadata. Runtime-suspended or unknown-state GPUs must not be probed for identity or telemetry if that could wake them. Optional providers report their own health and freshness. See [architecture.md](architecture.md) for current signatures and safety gates.

`GetCpuPowerStatus` may include `thermal-throttle-observations` (`a(sa{sv})`) when the kernel exposes standard read-only thermal-throttle counters. Each entry is keyed as `cpuN`; the optional `physical-package-id` and available core/package counters are readbacks, not live temperatures, instantaneous throttle state, cause attribution, or control permission. Linux repeats package counters for every CPU in the package, so clients must deduplicate by package ID before presenting package totals. Missing, malformed and unsupported counters are omitted. Show this section as diagnostic history with its source and freshness state; never infer that throttling is currently active from a nonzero accumulated count.

macctl's global status combines these APIs best-effort and labels each component with version, availability and freshness. GPU launch preferences are session-scoped and must not become a privileged system policy. Fan controls always go through macfand. The build-tree `macctl power profile <name>` command talks directly to power-profiles-daemon, validates the exact requested name against its advertised `Profiles`, and verifies `ActiveProfile` readback. It leaves access control to the provider and distribution policy; interactive denial/prompt behavior still requires qualification on supported versions. Human output reports `Active power profile: <name>`; `--json` reports schema version 1 with `operation=power.profile`, `success=true`, and `observed-profile`. maccontrold does not proxy this action. Unsupported actions return explicit errors rather than falling back to direct device writes.

## Graphics provider contract

The current DRM provider checks `power/runtime_status` before PCI IDs and omits identity when suspended or unknown. It does not open `/dev/dri`, poll temperature/utilization, change PCI state or write GMUX registers.

switcheroo-control is an optional source for desktop per-process launch preferences. Its documented D-Bus name is `net.hadess.SwitcherooControl`, object `/net/hadess/SwitcherooControl`, interface of the same name. The interface describes `NumGPUs` (`u`) and `GPUs` (`a(a{sv})`); each GPU dictionary can contain a display `Name` (`s`), `Environment` (`as`) as alternating name/value strings, and `Default` (`b`). maccontrold first checks `NameHasOwner`, so it does not trigger D-Bus activation when the provider is absent. The owner check times out after 250 ms; `Properties.GetAll` times out after 750 ms. Both operations are asynchronous and do not run in D-Bus method handlers. Parsing rejects mismatched counts, malformed/oversized data and more than 64 GPUs. The capability is present only while a valid snapshot is fresh; an older snapshot is marked stale and remains distinct from DRM identity. Use environment pairs only when a user asks to launch a particular application through the session client. Do not interpret launch metadata as runtime power permission or issue device power transitions. Cross-provider disagreement is reported with provider identities; entries are not silently combined based on display names. See [the interface XML change](https://mail.gnome.org/archives/commits-list/2019-December/msg01709.html) and [switcheroo-control's documented D-Bus name](https://sources.debian.org/src/switcheroo-control/3.0-4/README.md).

No graphics policy is advertised until supported actions, external display dependencies, conflicts, authorization and rollback have been qualified. In particular, `integrated-only`, `hybrid-auto` and `hybrid-discrete-available` are design candidates, not current controls. Radeon wake, suspend and power cycling require separate kernel/hardware qualification.

## Application bootstrap plans

### macctl

Keep the existing prototype in macfand authoritative while coordinating command names and JSON compatibility. The initial command surface may include `status`, `info`, `sensors`, `diagnostics`, `fan`, `gpu`, `power`, `battery`, `display`, `keyboard` and `overview`, but commands are usable only when the responsible service advertises the capability. Status needs no sudo. The client reports independent service failures and never implements policy itself. Revisit repository and package ownership before relocating the prototype.

### mac-applet

Create as a separate GTK project when repository bootstrap is authorized. Start with overview, cooling/sensors, hardware and diagnostics. Add graphics, power, battery and display controls only when their service exposes a validated action. Keep Xft DPI, GTK/Qt scaling, cursor and keyboard/trackpad preferences in the user session. Respect native themes, accessibility and reduced motion. Do not run as root or supervise macfand.

### mac-overview

Keep as a separate optional Xorg/i3 application. Use i3 IPC for layout and navigation, XComposite for visible client pixels, XDamage for updates, and copied images for hidden-workspace cache. Hidden windows cannot be promised live previews; absent captures use cached snapshots, app icons or placeholders. Avoid taking over Picom redirection, changing i3's tiling hierarchy or requiring Radeon. Touchégg can trigger overview entry/exit, but it does not expose compositor-grade per-frame touch positions for finger-follow transitions. Measure render frame times, missed 16.67 ms deadlines, input latency and idle CPU/memory at 2880x1800 on the Intel display GPU before any 60 Hz claim.

The reviewed MacOverview development branch (`codex/visible-preview-capture`, commit [`baa257a`](https://github.com/ablakely/mac-overview/commit/baa257a36be135a71881f24bfcb2c290f0f6342f)) implements i3 workspace/tree queries and optional visible-client previews through Picom's named pixmaps. Its workspace/output state remains sourced from i3 IPC; it does not consume or duplicate maccontrold's RandR topology API. This is a source review only; no checkout, build, or user-session test was performed here.

### linux-crackbook and package repositories

Keep kernel support in its independently maintained repository. Ordinary packages build on standard Linux distributions. Future signed stable/candidate Arch repositories are distribution infrastructure, not a MacControl runtime dependency. Signing keys, promotion and rollback need separate ownership; do not create them from this application repository.

## Current implementation status

This file specifies integration contracts and bootstrap plans; it does not claim the future clients or providers are implemented. maccontrold currently implements read-only cached platform inventory, power and CPU observations (including optional thermal-throttle counters), runtime-aware DRM enumeration and build-tree CLI methods. The existing macctl in macfand has a read-only maccontrold integration checkpoint on its development branch; it does not move CLI ownership into this repository. mac-applet and the session-display service remain specifications, while mac-overview and mac-connect remain independently maintained.
