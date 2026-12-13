# MacApplet integration contract

Status: UI and service contract only. No GTK application, tray applet, or user
settings backend is implemented in this repository.

## Process and ownership

MacApplet is a separate, unprivileged GTK application in its own repository. It
runs in the logged-in graphical session and never runs as root. It may start,
stop, or restart independently of macfand and maccontrold. Closing the window or
losing the session bus cannot affect thermal control or platform policy.

The applet composes services as independent providers:

- macfand owns fan control, thermal policy, sensor freshness and thermal
  history. Fan profile changes and configuration requests go only through its
  validated, authorized D-Bus API.
- maccontrold owns platform inventory and reports supported platform policy.
  Its current system API is read-only. Power-profile selection, when available,
  may use the existing power-profiles-daemon directly so authorization applies
  to the user client; do not proxy it through maccontrold. Other unavailable or
  unsupported actions remain disabled with an explicit explanation.
- The proposed session-display service owns per-session RandR observations.
  Display, Xft, cursor, GTK/Qt and gesture preferences remain user-session
  settings. It is not part of the privileged system daemon yet.
- MacOverview owns workspace presentation and i3 actions. MacApplet can open
  it or show its status, but does not issue i3 IPC on its behalf.

No page may write sysfs, SMC, PCI state, Xorg files or arbitrary paths. Service
availability is discovered at runtime. Missing providers are not represented by
zero values or inferred from the Apple model, kernel name or package install
state.

## Status composition

The overview displays each service's version, API major, health, freshness and
last error independently. A partial response is normal: for example, cooling
can be available while GPU or display observations are not. The UI must not
wait synchronously for a provider or poll faster than its advertised update
rate. Reconnects trigger a fresh capability read before controls are enabled.

Read-only status requires no sudo. Mutations are shown only when the owning
service advertises the capability and authorization contract. The UI displays
requested fan targets separately from observed RPM, and current sensor readings
separately from stale, invalid or unavailable observations. Thermal emergency
state remains visible and cannot be hidden by quiet-mode presentation.

## Initial pages

1. **Overview:** model, service health, current thermal state, battery, active
   display summary and actionable provider errors.
2. **Cooling and temperatures:** live sensor values and freshness, thermal
   history, independent fan RPM/control mode and advertised profiles.
3. **Graphics:** enumerated GPUs, display ownership, runtime state, PRIME
   preferences and only those policies the service supports.
4. **CPU and power:** utilization/frequency observations, active power profile,
   limits when supported, and throttling diagnostics. If
   `cpu.thermal-throttle-read` is advertised, show available kernel counters as
   accumulated history with freshness; deduplicate package counters by
   `physical-package-id`. These counters cannot establish current throttle
   state or its cause, and must not be presented as a live temperature or
   warning by themselves.
5. **Battery:** charge, capacity/health, cycle count, charge rate, adapter state
   and only hardware-validated charge thresholds.
6. **Display and Retina scaling:** monitor/output topology, modes, geometry and
   provider freshness; Xft DPI, per-toolkit scale and cursor settings are
   presented as distinct user-session mechanisms. The optional `global-xft-dpi`
   field reports the global X resource value only; it does not establish any
   application's effective scale. RandR-reported physical size
   and derived DPI are labeled as estimates; never convert them directly into
   a scaling change. Show the active mode dimensions separately from monitor
   geometry and expose RandR `current-transform-state` as server transform
   evidence only, so resampling can be investigated without asserting its
   cause.
7. **Keyboard and trackpad:** keyboard backlight observations and supported
   device settings; no undocumented SMC controls.
8. **Multitouch gestures:** Touchégg and MacOverview gesture mappings, with
   conflict detection and a visible indication of the active configuration.
9. **Hardware information:** capability-aware model, CPU, GPU, memory, battery
   and firmware inventory; omit unavailable fields instead of fabricating them.
10. **Diagnostics and maintenance:** provider health, sample age, bounded and
    redacted diagnostics, logs and qualification status.

## Tray and desktop behavior

The tray item is optional and uses the host's conventional status notifier
mechanism. It summarizes temperature/fan health, GPU power observations and
battery state. Quick profile actions appear only when the relevant service
advertises and authorizes them. Selecting “open monitor” or “overview” launches
the user application without elevating it.

Use native GTK widgets and theme colors. Support light and dark themes, keyboard
navigation, screen readers, high contrast and reduced motion. The target
includes Xorg/i3, conventional tray implementations and Retina scaling without
requiring Electron, a browser engine, the Radeon GPU or a custom kernel. Idle
CPU use should be negligible; update intervals are driven by service signals or
bounded timers.

## Compatibility and errors

- Discover capabilities and API majors at runtime. Unknown additive fields are
  ignored; unsupported methods are shown as unavailable.
- Preserve per-service failures in aggregate views. A broken display provider
  does not hide fan and battery state.
- Keep JSON and CLI schema versions separate from service API versions.
- Do not cache a mutation as applied until the service reports the observed
  result. On service loss, return the control to a disabled/unknown state.
- Keep display preferences and workspace settings inside the current user
  session. Do not send X11 credentials to the system service.

## Bootstrap and qualification

Create the separate GTK repository only after its owner-authorized bootstrap.
Begin with read-only overview, cooling/sensors, hardware and diagnostics pages.
Add controls only after the owning API implements validated mutation, stable
errors, authorization and recovery. Test provider absence, stale data, service
restart, partial status, high-DPI scaling, keyboard-only navigation, reduced
motion and tray absence before claiming desktop qualification.
