# maccontrold roadmap

## Phase 0 — Bootstrap
- [x] Establish independent repository, architecture and development instructions.
- [ ] Confirm license with owner before importing third-party implementation.
- [x] Add C/GLib/GIO Meson skeleton, test runner, explicit read-only development mode, and documented dependencies.
- [x] Define initial introspection XML and stable platform capability IDs; mutation errors remain future work.

## Phase 1 — Read-only platform service
- [x] Implement version, capabilities and typed read-only platform inventory.
- [x] Implement a typed immutable observation cache with monotonic timestamps, maximum age and stale/unavailable states; serve D-Bus platform data from a five-second refreshed cache.
- [x] Test private D-Bus method signatures, malformed parameters, unsupported methods, duplicate object registration, provider absence and missing files.
- [x] Test private bus name ownership conflict, bus absent at startup, bus loss/reconnect, API re-registration and stale D-Bus results. Provider-specific timeout remains open until a provider exists.
- [ ] Inventory DMI, CPU topology, memory, kernel/OS and safe hardware identifiers.
- [ ] Build and test without root or running system service.

## Phase 2 — Graphics and power
- [x] Enumerate DRM cards from sysfs, checking runtime status before reading PCI identity. Suspended devices are represented with identity unqueried; no render node or GPU telemetry is opened.
- [ ] Query switcheroo-control devices and cross-check its state without waking suspended GPUs.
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

Initial read-only C/GLib/GIO service skeleton exists on `codex/read-only-service-foundation`. It registers the API object, serves bounded DMI/CPU/OS/kernel/memory fields from fixed read-only paths, and reports graphics/power providers unavailable without inventing telemetry. Platform snapshot freshness and D-Bus reconnect behavior are synthetically qualified. No root deployment, mutation, GPU enumeration, battery provider, or package is qualified. Synthetic private D-Bus tests are separate from physical hardware qualification; continue platform inventory and read-only provider discovery.

## Checkpoint evidence (2026-12-13)

- `ninja -C /tmp/maccontrold-build`: passed with `-Wall -Wextra -Wpedantic -Werror`.
- `meson test -C /tmp/maccontrold-build --print-errorlogs`: passed; the Meson test executable covers API signatures, platform inventory/freshness, provider absence, malformed/unsupported calls, duplicate object registration, missing/oversized/invalid-UTF-8 metadata, and XML/runtime introspection parity.
- ASan/UBSan build and test passed; GCC `-fanalyzer` build and test passed.
- `sh tests/run-session-smoke.sh /tmp/maccontrold-build/maccontrold`: passed using a disposable D-Bus session. It verified name registration, duplicate-owner rejection, version/capability/platform replies, and SIGTERM cleanup.
- `DESTDIR=/tmp/maccontrold-stage ninja -C /tmp/maccontrold-build install`: passed; staged only `/usr/bin/maccontrold` and the API XML under `/usr/share/dbus-1/interfaces`. No host installation or activation unit was created.
- One initial manual private-session run read CrackBook DMI/CPU-present/OS/kernel/memory identity. Later host-backed smoke runs also performed read-only DRM runtime-status discovery and read PCI identity only for active/unsupported cards. They did not open `/dev/dri`, request GPU telemetry, access fans/SMC, or write hardware controls.
- Remaining at that checkpoint: license confirmation before importing third-party code; typed provider modules; system-bus disconnect/reconnect; stable custom error namespace; polkit only when typed mutations are introduced; no graphics, battery, display or power mutations are implemented.

## Follow-up provider checkpoint (2026-12-13)

- Added an immutable-value observation cache contract with monotonic timestamps, a bounded freshness age, explicit unavailable/fresh/stale states, and rejection of out-of-order provider completions.
- Added synthetic boundary tests for empty observations, invalid timestamps, exact freshness deadline, stale deadline, clock rollback, stale completion rejection, and replacement by a newer typed value.
- Normal, ASan/UBSan, and GCC `-fanalyzer` builds and Meson tests pass. Private D-Bus tests require an escalated test invocation in this sandbox because it otherwise forbids the temporary Unix sockets.
- The initial API was a provider utility; the next step was to use it for platform snapshots. Authorization remains deferred until validated mutations exist.

## Cached platform snapshot follow-up

- `GetPlatform` and `GetCapabilities` now serve cached platform observations. A main-context timer refreshes the bounded local-file inventory every five seconds; the D-Bus method dispatch path no longer opens platform files.
- Platform properties include `snapshot-state` and monotonic `snapshot-age-usec`; snapshots become stale after fifteen seconds. The first snapshot is collected before object registration.
- `GetCapabilities` constructs a new D-Bus value from cached stable string IDs. ASan caught a GVariant lifetime bug during the first cached implementation; it was corrected by storing owned strings rather than retaining a shared GVariant.
- Normal, ASan/UBSan, and GCC analyzer Meson tests pass. The private session smoke passes registration, duplicate ownership, read-only calls, and SIGTERM cleanup. Host discovery remained read-only.
- Remaining at the cached-snapshot checkpoint: stale result testing at the D-Bus boundary; typed graphics/power providers; license decision; no privileged mutations or system service are installed.

## D-Bus reconnect checkpoint

- The daemon now connects asynchronously, stays alive while the bus is unavailable, and retries with a capped 1/2/4/8/16/30 second backoff. A closed bus connection drops the registered object and name claim before reconnecting and registering a new connection.
- A live name-owner conflict remains a fatal startup condition with exit status 1; ordinary SIGINT/SIGTERM exits cleanly.
- `tests/run-bus-reconnect-smoke.sh` passed: daemon startup before bus availability, registration when a private bus appears, bus termination, continued daemon operation, bus restart at the same address, API recovery, and 200 concurrent cached status requests.
- Existing session smoke still covers duplicate ownership and read-only method replies. Rebuilt normal, ASan/UBSan, and analyzer configurations; the full Meson test suite and both smoke scripts pass.
- Remaining: provider-specific timeout tests once a bounded provider exists; system-bus/Polkit packaging; license decision; and typed hardware providers.

## Stale D-Bus observation checkpoint

- Added bounded service options for snapshot max age and refresh interval; production defaults remain 15 seconds and 5 seconds. Invalid age/interval settings are rejected.
- Added a D-Bus integration test using a 1-microsecond snapshot lifetime. `GetPlatform` reports `snapshot-state=stale`, exposes monotonic age, and omits stale platform values rather than presenting them as current.
- Normal, ASan/UBSan and GCC analyzer builds/tests pass; private D-Bus ownership, startup-loss, bus-restart, API recovery, and shutdown smokes also pass.
- No graphics, battery, power, display, or policy providers exist yet, so provider-specific execution timeout behavior is not implemented or qualified.

## System service packaging preparation

- Added D-Bus activation metadata, a read-only system-bus name policy, a static systemd unit, and a `sysusers.d` account definition. The unit runs without root, capabilities, devices, home access, or writable system paths and restarts only on failure.
- `DESTDIR=/tmp/maccontrold-stage-system ninja -C /tmp/maccontrold-build install` passed and staged the executable, introspection XML, D-Bus activation/policy files, systemd unit and sysusers fragment under `/usr`. `systemd-analyze verify --recursive-errors=no --root=/tmp/maccontrold-stage-system` and XML parsing passed.
- These are not installed or enabled on the host. Polkit is not applicable while the API is read-only. Runtime system-bus activation and sandbox behavior remain unqualified and must be tested in a disposable system bus/container before a package is released.

## Read-only DRM inventory

- Added a bounded DRM card sysfs provider. It reads `power/runtime_status` first and reads PCI vendor/device IDs and `boot_vga` only when the runtime state is `active` or `unsupported`.
- A suspended card is enumerated with `gpu-identity-state=not-read-while-suspended`; an unknown runtime state suppresses identity reads. No `/dev/dri` node, utilization, temperature, SMC, PCI power-state write, or Radeon wake is attempted.
- `GetGraphicsDevices` serves the cached inventory with per-device monotonic sample age/state. The `graphics.drm-enumeration` capability appears only when a card directory is present.
- Synthetic fixtures passed for suspended and active devices, including malformed identity sentinels on the suspended fixture, proving those attributes are omitted. Active IDs and boot VGA parse correctly.
- Normal, ASan/UBSan, and GCC analyzer synthetic fixtures pass. Host-backed read-only status discovery observed DRM runtime state; no display provider, switcheroo-control integration, GPU telemetry, power transition, or physical graphics qualification was performed.
- Remaining: switcheroo-control integration, active-provider/hardware cross-check, and runtime validation of the system-bus sandbox in a disposable system bus/container.
