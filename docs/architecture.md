# Architecture and initial contracts

## Component boundaries

maccontrold owns platform capability discovery and coordinates supported policy through existing providers. It does not implement kernel drivers, fan control, window management or phone/display transport. macfand owns cooling independently; MacOverview owns workspace presentation; MacConnect owns connectivity and remote-display transport. Clients tolerate any component being absent.

Start in C with GLib/GIO, Meson/Ninja, and testable provider interfaces. Keep hardware discovery, snapshot validation, policy, authorization, D-Bus serialization, and session display integration separate. Use a dedicated service account and minimum permissions where possible; no blanket root requirement. Do not install a privileged service in the initial development phase. The first service implementation only serves read-only methods and has a private-session development mode.

## System D-Bus API (proposed major 1)

Follow the existing MacControl integration contract:

- Bus and interface: `org.maccontrol.Maccontrold1`
- Object: `/org/maccontrol/Maccontrold1`
- `GetVersion() -> (ss)`: daemon version and API major string.
- `GetCapabilities() -> (as)`: stable capability identifiers.
- `GetPlatform() -> (a{sv})`: typed platform inventory plus `snapshot-state` and monotonic `snapshot-age-usec` freshness metadata.
- `GetGraphicsDevices() -> (a(sa{sv}))`: stable-per-boot IDs and typed observed properties.
- `GetPowerStatus() -> (a{sv})`: provider availability, observation freshness and power/battery/CPU data.
- `GetDisplayStatus() -> (a{sv})`: cached read-only backlight and keyboard-backlight observations.
- `GetPowerProfileStatus() -> (a{sv})`: cached read-only active and available profiles from the existing power-profiles-daemon.
- `GetCpuPowerStatus() -> (a{sv})`: cached cpufreq/EPP readback, RAPL interface capabilities, and read-only CPU thermal-throttle counters where the kernel exposes them. `thermal-throttle-observations` is `a(sa{sv})`; IDs are `cpuN`, and properties include `physical-package-id` and only the available core/package count and elapsed-time counters. At most 256 CPUs are scanned. Linux reports package counters for every CPU in that package, so clients must deduplicate package values by package ID. Missing or malformed counters are omitted. These counters report thermal-status events, do not identify the cause, and are not a control API.
- `GetPolicyOwnershipStatus() -> (a{sv})`: cached read-only systemd service-state hints for possible policy conflicts, with explicit limits on owner attribution.

The build-tree `macctl` integration prototype is an unprivileged client for the system service. It supports `status`, `info`, `gpu`, `power`, `battery`, `display`, `cpu`, and `diagnostics` queries. `--json` returns schema version 1 with method results nested by D-Bus method name. It has no sysfs access, sudo path, fan command, or maccontrold mutation method. `power profile <name>` is a separate direct request to the existing power-profiles-daemon: the client checks its advertised profiles, submits the standard `ActiveProfile` property request as the logged-in caller, then verifies the observed result. Debian's power-profiles-daemon 0.12 source checks the original D-Bus `sender` against the `net.hadess.PowerProfiles.switch-profile` Polkit action in its property setter ([source](https://sources.debian.org/src/power-profiles-daemon/0.12-1/src/power-profiles-daemon.c/)). Access control stays with the provider; exact policy defaults and interactive denial/prompt behavior require qualification on supported distributions. maccontrold does not proxy this request or claim ownership of power policy. The command accepts the provider's exact advertised profile name and does not map MacControl labels such as quiet/performance to guessed policies. The CLI is not installed: the existing client in macfand retains command ownership until the platform queries are integrated there without losing fan/sensor behavior.

Display status reads only standard kernel sysfs attributes. Backlight values are reported as raw current/maximum levels and a derived percentage; the daemon does not write brightness. Keyboard LEDs are selected by the `kbd_backlight` name suffix. Each discovery scans at most 128 directory entries, accepts at most 16 valid devices per class, reads each numeric attribute within 64 bytes, and rejects malformed, negative, zero-maximum, or out-of-range readings. Capabilities `display.backlight-read` and `display.keyboard-backlight-read` appear only when valid devices are observed. Display status has the same monotonic freshness metadata as the other cached provider snapshots.

Power profile status consumes `ActiveProfile`, `Profiles`, and optional `PerformanceDegraded` from power-profiles-daemon. It supports the modern `org.freedesktop.UPower.PowerProfiles` name/object and the legacy `net.hadess.PowerProfiles` alias/object by owner discovery. The profile list is the provider's advertised set; this method neither changes profiles nor claims that a profile maps to a particular hardware policy. The upstream API documents these property types and profile metadata in its [D-Bus reference](https://upower.pages.freedesktop.org/power-profiles-daemon/gdbus-org.freedesktop.UPower.PowerProfiles.html).

CPU status reads standard `/sys/devices/system/cpu/cpufreq/policy*` attributes (falling back to cpu0's cpufreq directory on older layouts) and bounded Intel/AMD RAPL package directories under `/sys/class/powercap`. Frequency and policy min/max values are driver-reported kHz readbacks, not commands or guaranteed physical clocks. Governor and energy-preference strings are reported as provided. RAPL counter range and constraint readbacks are used only to establish interface capability; energy counters are not sampled, constraint values are not exposed, and no setting is written. Scans, names, strings, and numeric ranges are bounded. The daemon does not select governors, set limits, infer policy ownership, or replace power-profile services.

`GetPolicyOwnershipStatus` adds read-only systemd unit observations for a bounded, documented list of common power-policy services (TLP, tuned, auto-cpufreq, laptop-mode, system76-power, and power-profiles-daemon). Active or activating units are labeled *possible policy conflicts*. This is only a warning signal: systemd reports unit state, not which process last wrote cpufreq/RAPL attributes or whether a service currently controls them. Custom unit names, non-systemd supervisors, transient managers, and direct client writes are outside the detection coverage. The response explicitly returns `coverage=known-systemd-units-only` and `owner-attribution=not-provided-by-systemd`; clients must not treat it as proof of ownership or as a safe authorization decision. The capability `power.policy-service-diagnostics` is advertised only while a provider snapshot is fresh. The bounded [`org.freedesktop.systemd1.Manager.ListUnits`](https://freedesktop.org/software/systemd/man/latest/org.freedesktop.systemd1.html) call is asynchronous, has a 750 ms deadline, and does not activate systemd.

Battery charge thresholds are discovered only when a supply reports `type=Battery` and exposes the standard `charge_control_start_threshold` and/or `charge_control_end_threshold` attributes. Values are read back as 0–100 percentages; contradictory start/end ranges are omitted. `GetPowerStatus` reports this provider independently of UPower so one provider can be unavailable while the other remains usable. The capability `battery.charge-threshold-read` authorizes read-only display; the sysfs ABI makes these attributes writable to authorized processes, but maccontrold has no setter and opens them read-only. See the [kernel power-supply ABI](https://github.com/torvalds/linux/blob/master/Documentation/ABI/testing/sysfs-class-power) and [power-supply class guide](https://docs.kernel.org/power/power_supply_class.html).

The current UPower snapshot is optional and cached. It includes `OnBattery` and, when available from the standard `DisplayDevice`, battery presence, percentage, state, energy/rate and time estimates. Missing fields are omitted; unavailable values are never encoded as zero. `provider-state` is `unavailable`, `fresh` or `stale`, and `snapshot-age-usec` is monotonic age. The `power.upower-status` capability is advertised only while a provider snapshot is fresh. This is observation only; UPower charge-threshold capability and CPU/power-profile ownership remain unimplemented.

Document complete introspection XML, property types and bounds before freezing signatures. Providers must have bounded execution time, independent availability/error state and monotonic observation timestamps. Platform inventory is cached, refreshed every five seconds, and marked stale after fifteen seconds. Current platform file reads are capped at 4096 bytes per file; refresh currently runs on the main context outside D-Bus method dispatch. Never substitute zero for unknown values. Avoid waking runtime-suspended GPUs through discovery. Unknown fields/capabilities are additive; incompatible changes require a new major interface.

`GetPlatform` removes stale platform values from the reply and returns explicit stale state and monotonic age. The service API allows bounded freshness/refresh timing for tests and future providers; production uses the documented 15 s/5 s defaults.

Stable error namespace proposal: `org.maccontrol.Maccontrold1.Error.*`, with Unsupported, InvalidArgument, NotAuthorized, ProviderUnavailable, Conflict, StaleData, Failed and Internal. The current read-only methods rely on standard D-Bus UnknownMethod and InvalidArgs errors; the custom error namespace is not implemented until typed mutations/provider failure contracts are introduced.

Typed mutation authorization, sender identity binding, stable error names,
provider boundaries and the privileged-helper constraint for this unprivileged
service are specified in [mutation-authorization.md](mutation-authorization.md).
No mutation methods or Polkit actions are currently installed.

The daemon connects asynchronously and keeps its main loop alive across bus loss. Reconnection uses capped exponential delays from one to thirty seconds. It drops service registration and ownership on connection close, then re-registers on a new connection. A live duplicate owner remains fatal instead of retrying in a loop. Service teardown cancels and drains every pending provider request, including systemd policy diagnostics, before releasing its final service reference; callbacks check the closing state and cannot publish into a detached service.

Initial package artifacts run the service as a dedicated unprivileged account with a system-bus name policy and a hardened systemd unit. D-Bus activation points to that unit. Read-only methods are available to local bus clients; no Polkit action is needed until privileged mutations exist. Staging these files does not enable or activate the host service.

Future typed mutations, not implemented or promised: SetPowerProfile(s)->s, SetGraphicsPolicy(s)->s, SetChargeThresholds(uu)->(uu). Validate supported values and caller identity; use Polkit or the responsible provider's existing authorization; return the observed result. Never accept arbitrary file paths, raw SMC keys, raw PCI power commands, arbitrary shell commands or unbounded requests.

## Providers

- Platform: DMI, OS release, kernel identity, CPU topology and memory; no unnecessary serial number publication.
- Graphics: DRM/sysfs and switcheroo-control; distinguish enumerated, active, suspended, unavailable and unknown. The current DRM inventory checks runtime status before PCI IDs and avoids identity reads while suspended. It never opens render nodes; GPU telemetry remains unavailable. switcheroo-control is queried asynchronously after a non-activating name-owner check, with 250 ms owner-lookup and 750 ms property-call bounds. Its typed launch environment is separate from DRM identity and is only metadata for a session client; it never implies power control. Provider entries retain their own monotonic freshness, and the capability is removed when its snapshot expires. External connector dependencies constrain policy.
- Power: UPower, existing power-profile provider, logind and standard power-supply/cpufreq interfaces. Standard battery thresholds only when supported. Backlight via documented interfaces with authorization.
- Cooling: consume independent macfand observations when useful, never own or write fan controls. Failure of either service must not compromise the other.
- Diagnostics: bounded and redacted snapshots with provider health, age, capability and failure reason.

## Display/session architecture

The platform service coordinates capabilities; an unprivileged per-user backend owns Xorg/RandR and toolkit settings using the authenticated user's session. Do not pass DISPLAY/XAUTHORITY into a privileged helper or allow the system daemon to arbitrarily control another user's session. The proposed session service identity, versioned read-only RandR API, bounds, freshness, errors, and qualification sequence are specified in [session-display-api.md](session-display-api.md); that document is a contract, not an implemented daemon.

Display model includes physical and logical monitor identity, connector/provider association, EDID where available, current/available modes, refresh, geometry, rotation, primary status and scaling capability. Logical MacConnect outputs are distinct from physical DRM connectors. Coordinate workspace placement with i3 IPC and MacOverview without taking over their policy.

Owner baseline: Intel-driven Retina eDP-1 2880x1800, Radeon-associated HDMI-1-3 Dell 1920x1080 at 60 Hz above it; XRandR/i3 active, owner confirmed visible picture. The mixed-DPI UI is oversized on Dell. .Xresources contains Xft.dpi: 136, but the queried active X resources and scale environment variables did not establish effective scaling. Both attempted RandR scale transforms caused cropping/partial coverage; exact cause unknown. Preserve unscaled working layout. No external hotplug wake qualification under experimental runtime PM.

Separate toolkit-native scaling, session-wide Xft/Xsettings, per-application overrides and framebuffer resampling. X11 cannot guarantee universal independent per-monitor application DPI. Advertise only supported mechanisms. Future Wayland backend can use its own compositor-specific capabilities.

Validate modes, transform/panning, framebuffer bounds, identities and provider capabilities before mutations. Snapshot old state; require explicit confirmation with timed rollback and safe fallback on partial failure, disconnect or session loss. Do not silently edit user configuration. Display profiles are opt-in and must not restore to the wrong connector/device. Never require Radeon power for a software-backed virtual monitor.

## Testing and packaging

Use synthetic sysfs roots and private D-Bus services with injected failure, malformed inputs, timeout, stale and disconnected provider cases. Isolate live session experiments in disposable Xvfb/i3 environments first. No physical mutation in automated tests. Test least privilege and bounded execution. Package independently for Arch with staged systemd/D-Bus/Polkit files and standard /usr paths; Debian later. Do not enable host units or alter host configuration during development.

See the linked upstream MacControl integration contract in README.md for existing client and provider compatibility requirements.
