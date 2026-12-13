# maccontrold roadmap

## Phase 0 — Bootstrap
- [x] Establish independent repository, architecture and development instructions.
- [ ] Confirm license with owner before importing third-party implementation.
- [ ] Add C/GLib/GIO Meson skeleton, test runner, explicit read-only development mode, and documented dependencies.
- [ ] Define introspection XML, error contracts and stable capability IDs.

## Phase 1 — Read-only platform service
- [ ] Implement version, capabilities and typed platform inventory.
- [ ] Implement bounded provider interface and monotonic freshness tracking.
- [ ] Test private D-Bus activation, malformed data, provider absence, timeout, reconnect and stale results.
- [ ] Inventory DMI, CPU topology, memory, kernel/OS and safe hardware identifiers.
- [ ] Build and test without root or running system service.

## Phase 2 — Graphics and power
- [ ] Enumerate DRM and switcheroo-control devices without waking suspended GPUs.
- [ ] Expose supported PRIME launch preferences; distinguish observed GPU state from desired policy.
- [ ] Read UPower battery/AC status, standard charge threshold capability and CPU/power profile telemetry.
- [ ] Read backlight and keyboard brightness capabilities.
- [ ] Verify independent behavior when macfand, UPower or switcheroo-control are unavailable.

## Phase 3 — Display management (early functional priority)
- [ ] Define user-session backend and authenticated session API.
- [ ] Read-only XRandR monitor/output/provider topology and i3 workspaces, including MacConnect logical displays.
- [ ] Support mixed-DPI discovery and distinguish global toolkit DPI from native per-monitor scaling and resampling.
- [ ] Investigate the recorded Reverse PRIME scaling/cropping failure without changing owner configuration.
- [ ] Validate arrangement, mirror/extend, resolution, refresh, rotation, primary and scaling proposals using synthetic fixtures.
- [ ] Implement transactional apply, confirmation timeout, rollback, disconnect recovery and saved profile identity checks.
- [ ] Test with isolated Xvfb/i3 fixtures, then separately authorize live Intel/Radeon and logical-display qualification.
- [ ] Expose capability-aware macctl display commands and MacApplet Displays page contract.

## Phase 4 — Authorized platform policy
- [ ] Implement only supported typed power profile, battery threshold, backlight and GPU policy actions.
- [ ] Validate authorization, caller lifetime, conflicting requests, provider failure and observed-result reporting.
- [ ] Keep unsafe/unqualified actions unsupported. No arbitrary sysfs or undocumented SMC writes.
- [ ] Qualify actual hardware actions separately with owner-approved recovery plans.

## Phase 5 — Client integration
- [ ] Coordinate existing macctl prototype in macfand; preserve fan commands and JSON compatibility.
- [ ] Integrate status/info/gpu/power/battery/display/keyboard/diagnostics namespaces incrementally.
- [ ] Specify MacApplet pages, independent service health and read-only/unsupported states.
- [ ] Coordinate MacOverview and MacConnect integration without mandatory dependencies.
- [ ] Decide future macctl repository and package ownership explicitly.

## Phase 6 — Packaging and release
- [ ] Build independent Arch packages and inspect staged contents.
- [ ] Validate systemd/D-Bus/Polkit policies, least privilege, upgrade/removal in isolated roots.
- [ ] Document installation, opt-in activation, rollback and supported hardware.
- [ ] Qualify real host operation and prepare release evidence before stable publication.
- [ ] Evaluate Debian packaging and other desktop backends.

## Qualification status

Documentation only at bootstrap. No implemented daemon, tests, hardware controls or package deployment. Source/build/fixture evidence and physical qualification are separate. Continue independent tasks when owner hardware evidence is needed.
