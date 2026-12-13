# maccontrold roadmap

## Current checkpoint — session supervisor and display pipeline lifecycle

- Added a combined private-bus integration test that wires the existing `McSessionSupervisor` state callback to `McSessionDisplayPipeline`, matching `session_main.c`'s lifecycle: first bus registration invalidates the snapshot, the worker publishes cached topology, and `GetDisplayTopology` returns the fresh generation to an unprivileged same-UID client.
- The test stops and restarts its private `GTestDBus`, verifies offline notification and service detachment, then checks automatic reconnection, fresh service ownership and a newer topology generation. It exercises production modules without launching the prospective session executable or reading host logind/X11 state.
- Added an executable-level test variant of `session_main.c` that links test-only logind stubs directly, without `LD_PRELOAD` or production test switches. It verifies session-ID mismatch exits before registering a service, valid identity allows the API to come online on a private user bus, an intentionally unavailable display is reported as `ProviderUnavailable`, and SIGTERM exits cleanly and releases the service name. The test does not read host logind state or connect to the host display.
- ABI review found that `XRRGetScreenResourcesCurrent` is a RandR 1.3 request, but the pre-1.5 fallback had called it even for RandR 1.2. Snapshot discovery now selects `XRRGetScreenResources` for negotiated 1.2, the current-resource request for 1.3+, and `GetMonitors` only for 1.5+. A synthetic RandR 1.2 regression asserts the legacy request is used and its CRTC monitor fallback remains valid. This does not replace a real old-server test.
- Full Meson build and all 19 test executables pass serially in normal, ASan/UBSan (`detect_leaks=0`), and GCC `-fanalyzer -Werror` configurations. The private system-bus service registration/read-only/SIGTERM smoke also passes and performs only read-only platform inventory discovery. `run-randr-events-xvfb.sh` and `run-xrandr-probe-xvfb.sh` are not runnable in this environment because `Xvfb` is not installed; prior isolated Xvfb evidence remains recorded below and this limitation is not hardware qualification.
- No host bus, desktop session, display, graphics or hardware controls were used; D-Bus lifecycle tests use private buses and synthetic topology only.
- Next: acquire a disposable X server to rerun the RandR/XSETTINGS event and disconnect matrix against the current tree, then test the actual build-only executable against a session-scoped Xvfb display. Keep installation and live-session deployment blocked until their separate review.

## Prior checkpoint — bounded RandR event delivery

- The XCB watcher now requests screen, CRTC, output, output-property and RandR resource-change notifications using a checked subscription request. Errors during subscription are reported before the source is attached.
- Event dispatch is capped at 64 events per callback. Remainder processing uses idle sources, and the file-descriptor source runs at `G_PRIORITY_DEFAULT_IDLE` so a continuous event stream does not outrank service work. One changed callback is emitted per batch; the caller still needs to debounce refreshes and run probes outside the main context.
- Private Xvfb generated 200 synthetic output-property changes. The watcher delivered multiple batches, and a 1 ms main-loop timer remained responsive. The event storm test passed normal, ASan/UBSan, and GCC analyzer builds. The full 17-test Meson suite and the XRandR/XSETTINGS probe matrix also pass in all three variants.
- `maccontrold-session` now routes watcher notifications into the existing display pipeline, keeps the two-second snapshot fallback, and retries watcher construction every two seconds after disconnection. The Xvfb storm drives that pipeline with a synthetic query worker. The session executable remains build-only and uninstalled.
- The Xvfb harness now stops the first server after event/pipeline qualification, waits for the watcher to mark its XCB connection lost, starts a fresh server, and verifies watcher reconstruction. The loss/reconnect test passes normal, ASan/UBSan, and GCC analyzer configurations.
- Xvfb does not establish behavior under a live compositor's event volume. The later lifecycle checkpoint above covers the combined supervisor/pipeline modules but still does not run the session executable or validate logind against a real session.

## Current checkpoint — global XSETTINGS discovery

- The read-only per-session display probe now retrieves the current screen's `_XSETTINGS_SETTINGS` property via its `_XSETTINGS_S<N>` selection owner. It adds `gtk-window-scaling-factor` and `xsettings-xft-dpi` only when valid integer records are available. Xft DPI is decoded from the documented 1024-units-per-DPI encoding; these are session-global settings, not per-monitor scale or effective application behavior.
- The parser enforces a 1 MiB property bound, 4096 records, valid XSETTINGS byte order and names, integer ranges, duplicate rejection for observed settings, safe padding/length arithmetic, and exact property consumption. Xlib reads are protected against selection-owner replacement with a server grab and remain inside the separate probe process.
- Synthetic tests cover both byte orders, multiple observations, unavailable DPI/no settings, invalid ranges, duplicate observations and truncation. A real Xvfb property-owner fixture verifies the published D-Bus variant fields through the actual probe executable; it also removes the selection owner and injects a truncated property, confirming both become omitted observations without failing topology discovery.
- Normal, ASan/UBSan (LeakSanitizer enabled for Meson tests), and GCC analyzer builds and all 17 Meson tests pass. The five-case Xvfb probe matrix including property-owner decoding and in-flight server loss passes in all three build variants; `git diff --check` passes.
- No host display, toolkit configuration, session bus/service, or hardware controls were accessed. The physical CrackBook DPI/toolkit configuration remains unqualified.
- Next: investigate toolkit overrides and session-wide versus per-monitor scaling sources, then qualify the read-only API contract against an isolated user-bus session service. Keep settings observational; do not automatically alter scaling or X resources.

## Current checkpoint — XRandR probe qualification

- Private Xvfb execution of the real display probe exposed two ABI edge cases missed by the stub fixtures: normal orientation can be reported with a zero/`RR_Rotate_0` mask, and virtual outputs may provide a current mode's dimensions without timing. Both now remain valid observations; mode refresh is explicitly marked unavailable and omitted instead of failing the whole topology or inventing a zero-Hz value.
- Probe failures now emit a bounded diagnostic on stderr while keeping stdout reserved for the length-framed D-Bus variant. Added synthetic coverage for zero-mask orientation and unavailable/incomplete mode timing, plus `tests/run-xrandr-probe-xvfb.sh` for RandR-enabled and disabled isolated servers.
- `CCACHE_DISABLE=1 meson compile -C /tmp/maccontrold-build` passed. The complete 16-test Meson suite passed in normal, ASan/UBSan, and GCC analyzer configurations. The optional real-probe Xvfb script passed all three configurations for extension-present topology serialization and extension-absent error behavior. ASan/UBSan was run with `ASAN_OPTIONS=detect_leaks=0` only for the external no-RandR invocation because libXrandr leaves a small extension-query allocation until process exit; the synthetic sanitizer suite itself passed with its normal leak checking.
- Xvfb is not a physical display, and this only qualifies one RandR 1.5 virtual screen. No active desktop, RandR configuration, host bus/service, or hardware was accessed or changed.
- Xvfb stop/restart coverage now verifies that a disconnected display returns promptly with an explicit error and that a fresh server produces a valid snapshot. This is between-request recovery only; loss during a blocked query remains covered by the synthetic child-cancellation fixture, not by a real server-loss race.
- Added a deterministic interposition fixture that pauses the real XRandR request after connection, stops Xvfb, and verifies that the isolated probe exits nonzero before a three-second timeout. The test runs against normal, ASan/UBSan, and GCC analyzer builds; ASan is placed first in `LD_PRELOAD` when needed. The server-death error is from Xlib's process I/O failure path, so the helper is still required to remain in the cancellable child process.
- `tests/run-xrandr-probe-xvfb.sh` passes all five cases (RandR present, RandR absent, already-disconnected server, restart recovery, and in-flight server loss) in normal, ASan/UBSan, and analyzer variants; the complete 16-test Meson suite remains separately applicable. No physical display or active session was queried.
- Next: qualify pre-1.5 CRTC fallback using a real server that can negotiate an older RandR version, then continue the per-session read-only display backend. Keep the packaged session daemon disabled until its lifecycle and installation boundary are reviewed.

## Current checkpoint — provider-owned profile authorization

- Updated build-tree `macctl power profile` to set D-Bus `ALLOW_INTERACTIVE_AUTHORIZATION` on the standard provider `Properties.Set` request, while retaining no-auto-start behavior, the original unprivileged caller, input/advertisement validation, bounded calls and readback verification. maccontrold still does not proxy this action.
- The private synthetic power-profile fixture inspects the received D-Bus message and asserts the interactive-authorization flag is present on mutation. Focused test passed normally, under ASan/UBSan, and GCC analyzer; the complete normal Meson suite passed 16/16.
- Build command: `CCACHE_DISABLE=1 meson compile -C /tmp/maccontrold-build`. Full tests: `meson test -C /tmp/maccontrold-build --print-errorlogs`. Focused sanitizer and analyzer tests also passed in `/tmp/maccontrold-asan` and `/tmp/maccontrold-analyzer`. Private-bus tests needed sandbox escalation for temporary sockets.
- No physical hardware, host power policy, system service, display configuration, or provider authorization agent was accessed. Distribution-specific prompts and Polkit defaults remain unqualified.
- Next: continue the read-only per-session display backend and isolated X11 qualification; do not duplicate i3 workspace control owned by MacOverview.

## Phase 0 — Bootstrap
- [x] Continue in the owner-created independent repository, architecture and development instructions.
- [ ] Confirm license with owner before importing third-party implementation.
- [x] Add C/GLib/GIO Meson skeleton, test runner, explicit read-only development mode, and documented dependencies.
- [x] Define initial introspection XML and stable platform capability IDs; mutation errors remain future work.

## Phase 1 — Read-only platform service
- [x] Implement version, capabilities and typed read-only platform inventory.
- [x] Implement a typed immutable observation cache with monotonic timestamps, maximum age and stale/unavailable states; serve D-Bus platform data from a five-second refreshed cache.
- [x] Test private D-Bus method signatures, malformed parameters, unsupported methods, duplicate object registration, provider absence and missing files.
- [x] Test private bus name ownership conflict, bus absent at startup, bus loss/reconnect, API re-registration and stale D-Bus results. Provider-specific timeout remains open until a provider exists.
- [x] Inventory bounded DMI, CPU topology, memory, kernel/OS and safe hardware identifiers.
- [x] Build and test without root or running system service.

## Phase 2 — Graphics and power
- [x] Enumerate DRM cards from sysfs, checking runtime status before reading PCI identity. Suspended devices are represented with identity unqueried; no render node or GPU telemetry is opened.
- [x] Query switcheroo-control devices with bounded asynchronous calls and keep its observations distinct from DRM identity, without waking suspended GPUs.
- [x] Expose fresh per-process PRIME launch metadata as capability-discovered observations; distinguish that metadata from observed GPU state and desired policy.
- [x] Read bounded UPower battery/AC observations and power-profile telemetry from documented read-only D-Bus properties; charge-threshold readback is provided by the standard power-supply sysfs ABI; changes remain unsupported.
- [x] Discover supported standard power-profiles-daemon profiles and active/degraded state through modern and legacy D-Bus aliases; no policy mutation is performed.
- [x] Read standard cpufreq governor/frequency/EPP and bounded RAPL package/constraint capabilities without sampling energy counters or writing limits.
- [x] Report a bounded list of known systemd power-policy service states as possible conflicts, while explicitly stating that unit activity is not proof of hardware policy ownership.
- [x] Read standard battery charge-threshold attributes from battery supplies only; expose validated values independently from UPower, with no write path.
- [x] Read backlight and keyboard-backlight capability/brightness observations from standard kernel sysfs, with bounds and stale-aware D-Bus output.
- [x] Verify provider absence independently: startup and provider loss do not require macfand, UPower, switcheroo-control, or power-profiles-daemon; stale readings are distinct from fresh capability advertisements.

## Phase 3 — Display management (early functional priority)
- [x] Define a per-graphical-session, unprivileged backend and versioned read-only API with session/UID binding, bounded XRandR snapshots, explicit freshness/errors, and no system-daemon X11 credentials. Contract: `docs/session-display-api.md` (specification only).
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
- [x] Integrate platform queries into the existing macctl prototype in macfand; preserve fan/sensor commands and JSON compatibility before installing a unified binary. Checkpoint `00d11e7` is on the macfand development branch; partial-provider coverage followed at `64e1c08`.
- [x] Add a build-tree-only unprivileged read-only macctl integration prototype with schema-versioned JSON and a disposable system-bus smoke test. It is deliberately not installed, avoiding a second binary alongside the existing fan client.
- [x] Integrate status/info/gpu/power/battery/display/keyboard/CPU/diagnostics namespaces incrementally into the macfand-owned client, with per-service availability and per-method errors.
- [x] Specify MacApplet pages, independent service health and read-only/unsupported states (`docs/mac-applet-contract.md`; specification only).
- [ ] Coordinate MacOverview and MacConnect integration without mandatory dependencies.
- [ ] Decide future macctl repository and package ownership explicitly.

## MacControl integration contract

The owner created `ablakely/maccontrold`; development is authorized on `codex/read-only-service-foundation`. Keep `main` unchanged. The C/GLib/GIO daemon owns platform inventory and supported platform policy only. It never owns cooling, which remains with standalone macfand, and it does not depend on the CrackBook kernel. macctl can be an unprivileged client in this repository unless repository ownership is explicitly changed.

`org.maccontrol.Maccontrold1` version 1 is read-only. Clients discover behavior through `GetCapabilities` and consume typed observations with freshness; they do not infer support from model or kernel strings. macfand's `org.maccontrol.Macfand1` remains independently available. macctl and MacApplet aggregate both services as separate providers and show partial availability. No GUI or client writes sysfs/SMC. Session display and workspace operations stay in user-session components; mac-overview owns i3 interaction and MacConnect owns transport/logical-display behavior.

Graphics discovery is capability based. The current DRM provider checks runtime status before PCI identity and suppresses identity reads for suspended or unknown devices. Future switcheroo-control support consumes its read-only system-bus GPU preference metadata; it must not turn launch preferences into system GPU power policy or initiate a wake. switcheroo-control documents `net.hadess.SwitcherooControl` at `/net/hadess/SwitcherooControl`, including `NumGPUs` (`u`) and `GPUs` (`a(a{sv})`) properties; validate exact property availability through introspection and tolerate absent or unknown properties. GPU dictionaries include a display `Name` (`s`), `Environment` (`as`) as alternating name/value strings, and `Default` (`b`). Use advertised environment pairs only for per-process launch preferences. Keep DRM inventory as independent evidence and label mismatches rather than silently merging identities. See [the switcheroo-control D-Bus interface](https://mail.gnome.org/archives/commits-list/2019-December/msg01709.html) and [current switcheroo-control package documentation](https://sources.debian.org/src/switcheroo-control/3.0-4/README.md).

No mutations are implemented. A later typed action requires a provider-owned capability, bounded validation, caller authorization, observed-result reporting, conflict handling, rollback where applicable, and synthetic failure tests. Read-only status remains usable when optional services are absent or restart. D-Bus snapshots use monotonic age and explicit unavailable/stale state. New fields and capability IDs are additive within API major 1; incompatible changes require a new major interface.

### Component bootstrap plans

- **maccontrold:** existing repository and read-only service foundation. Continue bounded provider snapshots (switcheroo-control, UPower, CPU/power and brightness) and isolated system-bus packaging tests before typed mutations.
- **macctl:** a non-installed build-tree prototype now verifies platform D-Bus reads. Integrate its method mapping into the existing macfand CLI before packaging or installing a second command. Discover each service/capability at runtime, return partial status, offer human and schema-versioned JSON output, and surface explicit unsupported/transport errors. Keep fan requests on macfand's authorized API.
- **mac-applet:** separate GTK repository. Begin with read-only per-service status and cooling/sensor history; expose controls only after the owner API advertises and authorizes them. Keep session display preferences outside the system daemon and never require root.
- **mac-overview:** separate optional Xorg/i3 repository. Use i3 IPC for layout and actions; XComposite/XDamage only through a cooperating preview provider. Hidden workspace images are cached snapshots or placeholders. Measure animation frame pacing, input latency, idle use and Retina rendering on Intel before claiming 60 Hz. Touchégg can trigger transitions but does not provide compositor-grade finger tracking.
- **linux-crackbook:** independently maintained kernel project. maccontrold reports discovered capabilities and never requires this kernel for ordinary inventory or service operation.

MacOverview has an owner-authorized development branch and remains an independent user-session application. No additional repository creation or default-branch update is implied by these plans.

## Phase 6 — Packaging and release
- [ ] Build independent Arch packages and inspect staged contents.
- [ ] Validate systemd/D-Bus/Polkit policies, least privilege, upgrade/removal in isolated roots.
- [ ] Document installation, opt-in activation, rollback and supported hardware.
- [ ] Qualify real host operation and prepare release evidence before stable publication.
- [ ] Evaluate Debian packaging and other desktop backends.

## Qualification status

Read-only C/GLib/GIO service foundation exists on `codex/read-only-service-foundation`. It serves bounded DMI/CPU/OS/kernel/memory and DRM inventory from fixed read-only paths, and reports unavailable providers without inventing telemetry. Platform freshness, D-Bus reconnect, and synthetic graphics observations are qualified. System service artifacts are staged and statically checked; no root deployment, mutation, battery provider, or package installation is qualified. Synthetic private D-Bus tests are separate from physical hardware qualification; continue provider discovery.

## Checkpoint evidence (2026-12-13)

- `ninja -C /tmp/maccontrold-build`: passed with `-Wall -Wextra -Wpedantic -Werror`.
- `meson test -C /tmp/maccontrold-build --print-errorlogs`: passed; the Meson test executable covers API signatures, platform inventory/freshness, provider absence, malformed/unsupported calls, duplicate object registration, missing/oversized/invalid-UTF-8 metadata, and XML/runtime introspection parity.
- ASan/UBSan build and test passed; GCC `-fanalyzer` build and test passed.
- `sh tests/run-session-smoke.sh /tmp/maccontrold-build/maccontrold`: passed using a disposable D-Bus session. It verified name registration, duplicate-owner rejection, version/capability/platform replies, and SIGTERM cleanup.
- `DESTDIR=/tmp/maccontrold-stage ninja -C /tmp/maccontrold-build install`: passed; staged only `/usr/bin/maccontrold` and the API XML under `/usr/share/dbus-1/interfaces`. No host installation or activation unit was created.
- One initial manual private-session run read CrackBook DMI/CPU-present/OS/kernel/memory identity. Later host-backed smoke runs also performed read-only DRM runtime-status discovery and read PCI identity only for active/unsupported cards. They did not open `/dev/dri`, request GPU telemetry, access fans/SMC, or write hardware controls.
- Remaining at that checkpoint: license confirmation before importing third-party code; typed provider modules; system-bus disconnect/reconnect; stable custom error namespace; polkit only when typed mutations are introduced; no graphics, battery, display or power mutations are implemented.

## Packaging staging review (2026-12-13)

- `DESTDIR=/tmp/maccontrold-stage meson install -C /tmp/maccontrold-build` staged only the daemon, D-Bus API XML/policy/activation files, systemd unit, and sysusers file under `/usr`; the build-tree macctl and optional XRandR helper were not installed.
- `xmllint --noout` passed for the staged API XML and D-Bus policy. `systemd-analyze verify` passed against the isolated staging root after temporary dbus.service/dbus.socket dependency stubs were supplied and removed.
- No package was installed on the host; the unit was not enabled or started.
- Added `docs/packaging.md` with install paths, privilege/activation rules, staging procedure, and release blockers. License selection remains an owner decision; Arch metadata and isolated upgrade/removal tests remain unfinished.

## System payload staging recheck (2026-12-13)

- Re-ran `DESTDIR=/tmp/maccontrold-stage-final meson install -C /tmp/maccontrold-build`. The staged payload contains only `/usr/bin/maccontrold`, the system D-Bus XML/activation/policy files, the systemd unit and sysusers entry. Build-tree `macctl`, `maccontrold-session`, and the XRandR probe are excluded.
- `xmllint --noout` passes on the staged interface and D-Bus policy. `systemd-analyze --root=/tmp/maccontrold-stage-final verify /usr/lib/systemd/system/maccontrold.service` passes when temporary `dbus.service`/`dbus.socket` dependency stubs are present in the stage; the stubs were removed after verification.
- No package was installed on the host; no unit was enabled or started. License decision, package metadata, upgrade/removal qualification and service activation remain open.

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

## switcheroo-control launch metadata checkpoint (2026-12-13)

- Added capability-gated read-only `switcheroo:N` graphics observations with provider name, GPU display name, default-GPU marker, launch environment pairs and provider-specific monotonic freshness. These remain separate from `drm:cardN`; the daemon does not infer physical identity from display names or issue GPU launch/power actions.
- The daemon asynchronously checks `NameHasOwner` without activating switcheroo-control, then reads `Properties.GetAll` with explicit 250 ms and 750 ms timeouts. Parsing is bounded to 64 GPUs and 2 MiB, validates `NumGPUs` against the array, checks property types and environment pair/name/value lengths, and rejects malformed data. The launch-metadata capability is removed when the cached provider snapshot expires; old entries remain marked stale until replaced or daemon restart.
- A synthetic private-bus provider test passed registration, `GetAll` decoding, fresh capability/observation publication, name loss, stale result retention/capability expiry and provider return/recovery. Normal and GCC `-fanalyzer` test runs pass.
- ASan/UBSan parser, platform, graphics and service tests pass. The private GDBus `Properties.GetAll` integration case is explicitly skipped in sanitizer builds on this host: GLib/GIO 2.90.2 reports a 140-byte LeakSanitizer allocation with all allocation frames inside its D-Bus worker/message decoding path. The same integration test passes normally without suppressing sanitizer findings.
- The provider remains optional and independently unavailable when the bus name has no owner. No physical GPU, SMC, fan, PCI power-state, runtime PM, or display mutation occurred. This does not qualify switcheroo-control/device cross-provider identity correlation or maccontrold system-bus sandboxing.
- Next: qualify the staged system-bus service in a disposable system bus/container, then add bounded UPower observations and provider health/freshness tests.

## UPower read-only observations checkpoint (2026-12-13)

- Added optional non-activating UPower owner discovery and asynchronous bounded property reads. GetPowerStatus serves a cache and never calls UPower synchronously. Startup and provider absence remain non-fatal.
- Read only OnBattery plus the standard DisplayDevice properties IsPresent, Percentage, State, energy/rate and estimated time fields. Unknown/missing properties are omitted; invalid percentages, negative or implausible energy values, and unbounded estimates are rejected. No charge-threshold support is inferred from UPower battery status.
- Provider calls have separate 250 ms owner and 750 ms property timeouts. Snapshot age uses monotonic time; provider loss leaves the last observation explicitly stale and removes power.upower-status from fresh capabilities. Switcheroo and UPower remain independent optional providers.
- Synthetic parser tests cover typed values, battery state mapping, invalid/absent battery percentage omission and invalid input. A private-bus integration test covers fresh AC/battery data, provider disappearance, stale cache retention, capability expiry and provider recovery.
- meson test -C /tmp/maccontrold-build --print-errorlogs: passed (normal private-bus integration enabled). meson test -C /tmp/maccontrold-asan --print-errorlogs: passed (parser and other service tests; private Properties.GetAll tests skipped for this host's GLib/GIO worker-thread LeakSanitizer allocation). GCC -fanalyzer build and full synthetic suite passed, including private D-Bus provider tests.
- During test development, gdb exposed a double unref in the test's own reply handling; the fixture was corrected and rerun. No product refcount finding remains in the normal suite.
- No host UPower service, battery control, charge threshold, physical GPU, system policy, or hardware mutation was used. The behavior is synthetic and does not qualify UPower availability or field support on a specific machine.
- Next: qualify the staged system-bus service in a disposable service manager/bus, then implement independent standard backlight and power-profile observations.

## Read-only brightness observations checkpoint (2026-12-13)

- Added cached GetDisplayStatus with separate backlight and keyboard-backlight inventories from /sys/class/backlight and /sys/class/leds/*kbd_backlight. This service only reads; brightness writes remain unsupported.
- Discovery is bounded to 128 directory entries and 16 valid devices per class. Device names, byte counts, integer syntax, current/max consistency and maximum values are validated. Missing or malformed controls are omitted instead of reported as zero.
- Capability IDs are display.backlight-read and display.keyboard-backlight-read and appear only when a corresponding valid device is observed. Values include raw current/max and derived percentage; observations include monotonic snapshot freshness.
- Synthetic fixtures cover one valid display backlight, one valid Apple-style keyboard backlight, current above maximum, and zero maximum. The D-Bus introspection XML and runtime method table are parity-tested.
- Normal, ASan/UBSan and GCC -fanalyzer suites passed, including synthetic sysfs fixtures; the normal and analyzer runs also exercise private D-Bus API serialization. Offline systemd unit validation passed in /tmp/maccontrold-stage-system with temporary dbus.service/dbus.socket dependency stubs; systemd-analyze security reported exposure level 2.8 (OK).
- tests/run-system-bus-smoke.sh passed on a disposable system-type bus. It loaded the shipped D-Bus policy, registered the manually started service, verified GetVersion and GetDisplayStatus, restarted the bus, verified daemon reconnection, and shut down cleanly. Systemd D-Bus activation remains unqualified because this host does not run a system service manager.
- No host brightness was changed, no system package/unit was installed or started, and no physical display policy was modified.
- Next: rerun sanitizer/analyzer qualification, validate the D-Bus system policy on a disposable bus, then add standard power-profile readback if an existing provider exposes it.

## Power profile readback checkpoint (2026-12-13)

- Added cached GetPowerProfileStatus and the fresh-only capability power.profile-readback. This reports only provider state, the provider's active profile, its advertised profile list, and optional performance degradation reason.
- Supports both documented D-Bus aliases: org.freedesktop.UPower.PowerProfiles at /org/freedesktop/UPower/PowerProfiles and legacy net.hadess.PowerProfiles at /net/hadess/PowerProfiles. Discovery is non-activating and asynchronous, with bounded owner/property call timeouts.
- Parses documented ActiveProfile (s), Profiles (aa{sv}) Profile/Driver entries, and optional PerformanceDegraded (s). Lists are capped at 16, strings are length/UTF-8 bounded, duplicate profile names and active profiles absent from the provider list are rejected. No profile selection, profile hold, CPU governor, or power-limit action is performed.
- Normal private-bus tests cover parser bounds, modern alias discovery, stale retention after provider loss, and fallback/recovery through the legacy alias. Normal, ASan/UBSan, and GCC -fanalyzer builds and suites all pass; provider Properties.GetAll integration is skipped in ASan due the separately documented host GLib/GIO worker-thread LeakSanitizer allocation.
- Interface types and alias/path compatibility were checked against the [upstream power-profiles-daemon D-Bus reference](https://upower.pages.freedesktop.org/power-profiles-daemon/gdbus-org.freedesktop.UPower.PowerProfiles.html) and [Debian's generated reference](https://freedesktop-team.pages.debian.net/power-profiles-daemon/gdbus-org.freedesktop.UPower.PowerProfiles.html). Capability still means read-back availability only; it does not establish that a profile is safe or supported for direct control.
- No host power-profile provider was called, no profile was selected, and no power policy changed.
- Next: finish sanitizer/analyzer qualification, then investigate read-only standard CPU governor/energy-preference/RAPL observations and power-policy ownership conflicts.

## CPU and RAPL readback checkpoint (2026-12-13)

- Added GetCpuPowerStatus with fresh/stale/unavailable state and capability IDs cpu.frequency-policy-read, cpu.energy-preference-read, and cpu.rapl-read. Discovery reads standard cpufreq policy paths and falls back to the cpu0 path when the policy directory is absent.
- Reports driver-reported frequency and policy min/max kHz, scaling driver/governor and available values, active/available energy preference, and RAPL package name plus presence of an accessible energy counter/range and consistent power-limit constraint metadata. No energy counter is periodically sampled; power-limit values are not exposed.
- Directory scans are capped at 32 CPU policies and 32 RAPL entries, with 16 RAPL constraints inspected per entry, 4 KiB maximum text attributes, 128-byte identifiers, and bounded numeric fields. Malformed/contradictory values are omitted. The read-only provider does not imply that maccontrold owns CPU or package-power policy.
- Synthetic tests cover CPU policy/EPP values, RAPL counter range and consistent constraints, malformed policy data, contradictory constraints, and explicit unavailable state. Normal, ASan/UBSan, and GCC -fanalyzer build and service suites pass; provider D-Bus integration remains in the normal/analyzer runs and is skipped under ASan due the documented GLib/GIO worker allocation.
- Session smoke passed duplicate-name rejection and SIGTERM cleanup; reconnect smoke passed bus loss/recovery and 200 concurrent read requests; disposable system-type bus smoke passed policy loading, API registration, cached display/CPU power methods, bus restart, and shutdown.
- DESTDIR install staging passed for the binary, API XML, system D-Bus service/policy, systemd unit and sysusers file. Offline systemd verification passed with temporary dbus.service/dbus.socket placeholders; security exposure score remains 2.8 (OK).
- Host-backed status smoke read only DMI/CPU/kernel/memory identity, DRM runtime state/active-card identity, backlight attributes, CPU cpufreq/EPP attributes, and RAPL range/constraint metadata. It did not sample the energy counter or write a governor, EPP, RAPL constraint, brightness, thermal control, GPU state, or any host power policy.
- Next: qualify sanitizer/analyzer and the disposable system bus, then investigate standard charge-threshold capability discovery and conflicts with existing CPU/power policy services.


## Battery charge-threshold readback checkpoint (2026-12-13)

- Added bounded read-only discovery for standard `charge_control_start_threshold` and `charge_control_end_threshold` attributes on supplies reporting `type=Battery`. Values outside 0–100, malformed values, and contradictory start/end pairs are omitted. Non-battery supplies are ignored.
- `GetPowerStatus` exposes charge threshold observations and freshness independently of UPower presence. `battery.charge-threshold-read` is advertised only when a valid value was observed. No setter or arbitrary sysfs access is exposed.
- Synthetic fixtures verify a valid BAT0 (50/80), contradictory BAT1, malformed BAT2, and an AC supply containing a misleading threshold attribute. The service test verifies UPower remains unavailable while threshold readback is fresh.
- Normal `-Werror` build and private-D-Bus Meson suite passed. ASan/UBSan and GCC `-fanalyzer` builds and suites also passed; the sanitizer build skips provider `Properties.GetAll` integration cases because this host GLib/GIO build reports a worker-thread allocation leak. Session, reconnect (including 200 concurrent cached requests), and disposable system-type bus smoke scripts passed.
- The ABI allows those attributes to be writable at kernel level, but maccontrold opens them with `O_RDONLY` and implements no mutation API. See the [kernel power-supply ABI](https://github.com/torvalds/linux/blob/master/Documentation/ABI/testing/sysfs-class-power) and [power-supply class guide](https://docs.kernel.org/power/power_supply_class.html).
- No host battery threshold was read or changed; physical battery capability remains unqualified.
- Next: review typed mutation authorization only after the affected provider supports capability validation, ownership checks, observed-result reporting, and rollback; read-only unit observations do not establish control ownership.

## Policy service diagnostics (2026-12-13)

- Added `GetPolicyOwnershipStatus`, backed by an asynchronous 750 ms `systemd1.Manager.ListUnits` request with no service activation. It reports observed state for a bounded list of common systemd power managers and labels active/activating matches as *possible conflicts*. Fresh data advertises `power.policy-service-diagnostics` through `GetCapabilities`.
- The response states `known-systemd-units-only` coverage and `not-provided-by-systemd` ownership attribution. Sysfs CPU/RAPL values do not identify their last writer; this diagnostic is not ownership proof and must not authorize future policy writes.
- Parser tests cover active TLP, inactive power-profiles-daemon, unrelated active services, malformed reply types, and unavailable-provider status. A private-bus integration test returns a synthetic active `tuned.service` from ListUnits and verifies the possible-conflict response.
- Normal and GCC `-fanalyzer` suites pass, including the positive systemd D-Bus path. ASan/UBSan passes for the parser and other service tests; the private systemd D-Bus round trip is skipped there because this host GLib/GIO runtime reports a 140-byte worker-thread allocation leak in D-Bus message decoding.
- The disposable system-type bus smoke verifies the new method is registered and returns bounded known-unit coverage when systemd is absent. No host service state was queried for feature qualification, and no policy was changed.
- Next: keep mutation work behind provider-specific validation and explicit authorization; sysfs values plus unit state cannot safely establish who owns CPU or RAPL policy.

## Read-only macctl integration prototype (2026-12-13)

- Added a build-tree-only CLI covering status, platform info, GPU, power, battery, display, CPU, and diagnostics queries. The client only calls maccontrold's documented D-Bus methods, has no sudo/sysfs/hardware mutation path, and returns nonzero on transport/service errors.
- `--json` emits schema version 1 and method-keyed results. The disposable system-bus smoke runs `macctl --json status`, parses the document with Python's standard JSON parser, and checks API version, platform, policy status and provider-state fields.
- Normal, ASan/UBSan and GCC `-fanalyzer` builds passed. The complete service/parser test suite and all session, reconnect and system-bus smokes passed. DESTDIR staging contains maccontrold and service artifacts only; the prototype client is intentionally not installed.
- The existing macctl in macfand owns fan/sensor commands and JSON compatibility. This prototype must be merged into that client before the unified executable is packaged; it is kept out of installed files to avoid command collision.
- No hardware controls or host policy were accessed or modified.
- Follow-up lifecycle review found teardown drained pending switcheroo, UPower and power-profile calls but omitted the asynchronous systemd policy-diagnostics request. `mc_service_unregister()` now waits for that cancellable callback as well before dropping the service reference. A private synthetic systemd manager holds `ListUnits` open during unregister; cancellation completes before the delayed remote reply, which is safely discarded.
- Normal Meson tests and GCC `-fanalyzer` tests pass after the change; ASan/UBSan tests pass with the documented GLib/GIO provider-D-Bus skip. Private session registration/duplicate-owner/SIGTERM smoke and bus loss/reconnect with 200 concurrent read-only requests pass. No hardware controls or host policy were accessed or modified.
- The existing macfand `macctl` now integrates read-only maccontrold methods and preserves independent component status. JSON results retain typed provider freshness fields. Private tests cover D-Bus variants/dictionaries, bounded responses, and partial provider errors.
- The read-only session-display contract is specified in `docs/session-display-api.md`; no XRandR backend or live display changes are claimed. No host display configuration was read or changed during this specification work.
- A disposable integration run compiled the existing macfand `macctl` with its test-only session-bus option, started the actual maccontrold binary on a private bus, and validated aggregate status plus CPU method routing. The system daemon returned its own provider/freshness data; macfand was correctly shown unavailable. The test did not invoke fan APIs or mutate hardware.
- Added dependency-light session identity encoding/decoding with bounded UTF-8 session IDs and malformed-name tests; no session daemon or X display connection is implemented.
- Added an optional synthetic topology validator with monitor/output identity, geometry and mode timing bounds. Normal tests, ASan/UBSan direct unit tests (`detect_leaks=0` due host LeakSanitizer failure), and GCC `-fanalyzer -Werror` builds pass. The complete normal Meson suite passes with private D-Bus tests enabled. The sanitizer build's bus-dependent test timed out because dbus-daemon could not bind a temporary socket in the sandbox; session-specific tests passed directly under ASan/UBSan.
- No host display was queried or modified. No live session provider or XRandR integration is implemented.
- The synthetic parser now validates provider mappings, output membership and multi-output monitor/clone groupings, as well as malformed and dangling references. Xvfb/live provider qualification remains outstanding.
- Added an optional libXrandr snapshot helper with RandR 1.5 monitor objects and a pre-1.5 active-CRTC fallback. It compiles in this environment, validates bounded topology records, and has no system-daemon link or mutation path. This synchronous helper is not yet qualified for deployment.
- The snapshot and synthetic topology now report/validate active output state, current mode, rotation and reflection; dangling current-mode references and unsupported transforms are rejected. Provider/GPU mapping is not reported.
- Available modes are explicitly scoped to each output, and current-mode references must resolve within that output's mode list.
- RandR mode-ID lookups now use a bounded hash index rather than repeated linear scans through the server mode table.
- Added a synthetic XRandR API fixture covering RandR 1.5 monitors, pre-1.5 CRTC fallback, extension absence, bounds, bad timing, dangling IDs, transforms, and current mode. Normal, ASan/UBSan (`detect_leaks=0`), and GCC `-fanalyzer` fixture runs pass. No live X server was opened.
- `Xvfb` is not installed on this build host, so protocol behavior, topology-change events, and server-loss handling remain untested. No host X display was opened.
- Added a main-context refresh coalescer with bounded delay and cancellation. The 100-event burst and cancellation tests pass. It does not run the synchronous provider asynchronously or provide a query deadline.
- Added a single-flight query controller with a two-second maximum deadline, generation-tagged completion, stale completion rejection, and one follow-up after an in-flight invalidation. Synthetic timeout, stale-completion and follow-up tests pass.
- Corrected timeout ownership: the query slot remains occupied until the worker drains, while its result is marked expired, preventing overlap if cancellation takes time.
- Added D-Bus topology serialization for monitor/output/provider arrays, per-output mode lists, primary/transform metadata, screen geometry and freshness. Tests confirm nested signatures, identifier bounds and the one-MiB response limit.
- Added a separately registered session-service API with per-session bus-name ownership, asynchronous caller-UID checks, cached freshness enforcement, stable errors and no mutation methods. Private-bus tests cover API signatures, separate session names, duplicate owners, unavailable/stale snapshots, malformed parameters and UID mismatch during service construction.
- Extended the private session-service test with 96 concurrent calls, 200 sequential calls, unsupported-method and malformed-argument checks, disconnected startup rejection, provider-connection loss and service recreation. Full normal Meson suite passes (8/8); the ASan/UBSan session-service test passes with `detect_leaks=0` (GTestDBus/GLib teardown reports retained allocations with LeakSanitizer enabled); GCC `-fanalyzer` rebuild passes. A 200-call concurrent burst exceeded the test bus daemon's own 128-reply limit, so the fixture now stays under that external limit while separately sustaining sequential traffic.
- The service constructor uses bounded synchronous name acquisition (1 s) and is unsuitable for a latency-sensitive loop. Request handling is asynchronous, with at most 64 concurrent credential lookups. The module assumes a single GLib main context; it does not reconnect automatically, and the supervisor must replace it after bus loss.
- No live user bus, logind session, X server, display layout, or hardware controls were accessed or modified.
- Added an asynchronous per-session bus supervisor with a two-second connection deadline, bounded exponential retry, explicit unavailable/online transitions, loss cleanup and fresh service registration. Private-bus tests pass for bus absent at startup, retry recovery, bus restart, and service re-registration. Normal and GCC `-fanalyzer` suites pass 9/9; the supervisor fixture passes ASan/UBSan with `detect_leaks=0` for the GLib test-bus teardown limitation. The module is not wired into an installed process.
- Added a single-flight GTask worker primitive with cancellation, bounded `a{sv}` output, main-context completion, and deferred user-data destruction until in-flight work drains. Synthetic tests cover overlapping starts, cancellation, malformed output, and teardown while a deliberately non-cancellable worker is still running.
- Connected invalidation coalescing, the monotonic query deadline controller, cancellable worker and cached session service. Results from a previous bus/service generation are discarded, and current successful results update only the service cache. A delayed synthetic query fixture changes service connections mid-flight and verifies stale rejection and follow-up publication.
- Normal and GCC `-fanalyzer` suites now pass 11/11. All synthetic session fixtures pass ASan/UBSan with leak detection disabled; private service, supervisor and pipeline fixtures were also run directly under ASan/UBSan with private buses. LeakSanitizer remains disabled for GLib/GTestDBus teardown; no ASan or UBSan findings were reported.
- No live user bus, logind session, X server, display layout, or hardware controls were accessed or modified.
- Review of the authoritative X.Org `XSetIOErrorHandler` documentation found that Xlib I/O failure is fatal to the client process. Added a disposable unprivileged XRandR probe executable and a bounded length-framed `a{sv}` protocol; the parent validates response type, canonical form, size and trailing data, and cancellation kills the child. The helper is compiled but not installed or wired to a session daemon executable.
- Synthetic subprocess tests pass for valid framing, nonzero exit, oversized, truncated, malformed and trailing responses, and cancellation of a stalled child. The synthetic query is connected through worker, cache pipeline and service in a private-bus fixture. No live X server was opened.
- Normal and GCC `-fanalyzer` suites pass 13/13. Probe protocol and probe-to-service fixtures pass ASan/UBSan with `detect_leaks=0`; no ASan or UBSan findings were reported. The real Xlib probe binary was built but not executed.
- Added a build-only `maccontrold-session` entry point that validates the current logind session ID, UID, active status, inherited `XDG_SESSION_ID`, `DISPLAY`, and `x11` or Xorg-on-`tty` session type before constructing the supervisor/pipeline. Supervisor status now carries the borrowed live service pointer so the pipeline can clear it on bus loss and refresh after reconnection.
- The entry point and probe were compiled but not executed; no live session or display was queried. Normal and analyzer suites remain 13/13; ASan/UBSan probe and pipeline fixtures pass with the documented LeakSanitizer setting.
- Added pure tests for logind/session policy: matching X11 and Xorg-on-TTY sessions pass; mismatched session IDs/UIDs, inactive/root/Wayland sessions, and missing/overlong displays fail closed. Added a prospective unprivileged systemd user unit, kept out of the install payload. `systemd-analyze verify --user` passes on a temporary copy with the executable substituted because the actual session executable is intentionally not installed.
- Normal, GCC `-fanalyzer`, and ASan/UBSan/LeakSanitizer Meson suites pass 14/14, including private D-Bus service, supervisor, and pipeline fixtures. LeakSanitizer initially found two concrete ownership issues: `McSessionWorker` added an extra reference to already-owned nonfloating query results, and the session service discarded synchronous `ReleaseName` reply variants and added an unnecessary reference to the topology reply. Both are corrected; targeted leak-enabled service and pipeline tests and the full sanitizer suite now pass without leak reports.
- DESTDIR staging still contains only the previously qualified system daemon payload; the build-only session daemon, Xlib probe, and user unit are absent. The staged D-Bus XML/configuration passed `xmllint`. The prospective user unit passes `systemd-analyze verify --user` using a temporary copy with `/usr/bin/true` substituted for the not-yet-installed daemon.
- Read-only GitHub issue lookup found no open issues at inspection time. Refreshed `docs/session-display-api.md` to reflect the build-only executable, logind policy gate, active pipeline/service connection, and remaining gaps.
- Current package staging confirms no session component reaches the install payload. `systemd-analyze verify --user` validates only a temporary unit copy with its unavailable executable substituted; this does not qualify a deployable user unit.
- No session daemon or real Xlib probe was executed. No logind session, desktop bus, display server, output arrangement, or hardware was accessed or changed. `Xvfb` is unavailable, so real helper protocol and X server loss behavior remain blocked on test infrastructure.
- Reviewed and tightened the `GetDisplayTopology` ownership transfer. `McSessionWorker` now sinks only floating query results and takes ownership of ordinary full-reference results; both success and constructor-failure `ReleaseName` replies are explicitly unreffed.
- `meson test -C /tmp/maccontrold-build`, `meson test -C /tmp/maccontrold-analyzer`, and `meson test -C /tmp/maccontrold-asan` all pass 14/14 after the fixes. LeakSanitizer is enabled in the final ASan build; no reports remain.
- Lifecycle review found the build-only session process published one initial snapshot but had no invalidation source, so its one-second cache would expire without refresh. Added a two-second main-context polling invalidation while the user bus is online, with the existing 100 ms coalescer, worker and two-second query deadline. The topology freshness allowance is now five seconds to account for bounded query/retry time; polling is explicitly temporary until RandR event monitoring is qualified.
- The session executable remains build-only and unrun. `Xvfb` is unavailable, so helper behavior and real polling latency have not been measured. No active display or bus was queried.
- Re-run normal, GCC `-fanalyzer`, and ASan/UBSan/LeakSanitizer suites after the polling change: all three pass 14/14. `git diff --check` passes.
- DESTDIR staging was repeated after the session refresh changes. The stage contains only the existing system daemon, D-Bus files, systemd system unit and sysusers file; the session executable, Xlib probe and user unit are absent. No service was installed or enabled on the host.
- Reviewed `docs/maccontrol-integration.md` and `docs/mac-applet-contract.md`: MacOverview remains a separate unprivileged i3/X11 provider, with cached rather than promised live hidden-workspace previews and no display-service coupling. Its remaining independent bootstrap work is assigned to the mac-overview repository; no repository was created here.
- Added an optional XCB RandR watcher with a separate nonfatal XCB connection and GLib fd source. Screen, CRTC, output, and output-property events only invalidate the existing pipeline; all topology reads remain in the cancellable, disposable Xlib helper. A dead event connection drops the watch and leaves the two-second fallback poll active. Builds without `xcb-randr` retain polling only.
- Added synthetic event-type classification tests. Full normal, GCC `-fanalyzer`, and ASan/UBSan/LeakSanitizer suites now pass 15/15. The actual subscription, topology-change delivery, and X server restart remain unqualified because Xvfb is unavailable.
- Updated the session API and packaging contracts with the event watcher, its read-only scope, optional dependencies, fallback behavior, and qualification limits.
- Startup-safety review found `xcb_get_extension_data()` and the RandR version reply accessor can wait synchronously for an X server. Removed the watcher from the session executable and its link set; it remains an independently tested experimental library. The session process now starts its GLib/D-Bus loop without XCB initialization and relies on bounded periodic polling. Reintegrate events only after an asynchronous, cancellable lifecycle is designed and tested; Xvfb is also needed for event delivery and server-restart behavior.
- Added CPU thermal-throttle readback from the standard per-CPU `thermal_throttle` sysfs files. Counters parse as full unsigned 64-bit values, malformed and unavailable fields are omitted, and output is capped at 256 CPU directories. Package observations retain `physical-package-id`; docs explain the kernel's package counter is repeated per CPU and clients should deduplicate. No cause or current throttle state is inferred, and no control path was added.
- Synthetic D-Bus fixture covers valid core/package counters, values larger than 32-bit/1e12, physical package identity, and malformed sibling CPU data. The capability is advertised only when valid counters exist. Normal, GCC `-fanalyzer`, and ASan/UBSan/LeakSanitizer suites pass 15/15 after making a worker cleanup test wait for asynchronous task-data destruction instead of assuming its timing.
- Added a second service registration with cpufreq and RAPL observations removed while throttle counters remain. `GetCpuPowerStatus.provider-available` stays true and returns the throttle-only observation, verifying systems exposing only thermal counters are not mislabeled unavailable.
- Kernel source documentation states the files are read-only and package counts are broadcast to CPUs in each package: [Intel thermal throttle documentation](https://kernel.googlesource.com/pub/scm/linux/kernel/git/linusw/linux-pinctrl.git/%2B/refs/heads/for-next/Documentation/admin-guide/thermal/intel_thermal_throttle.rst).
- Rebuilt and reran the full normal, GCC analyzer, and ASan/UBSan/LeakSanitizer suites after the startup change: all pass 15/15. The session executable now links without `xcb-randr`; synthetic event-classifier coverage remains in the standalone watcher test. `git diff --check` passes. No X server, session daemon, host service, or hardware was accessed.
- Added synthetic shutdown-during-query coverage: the test waits until the provider has entered its slow query before freeing the pipeline, then confirms publication is suppressed, cancellation drains, and provider data is destroyed once after worker cleanup. Existing reconnect coverage still proves a stale first result is dropped and a fresh second query publishes. Focused test is 2/2; full normal, GCC analyzer, and ASan/UBSan/LeakSanitizer suites pass 15/15.
- Updated the macctl and mac-applet integration contracts for the CPU thermal-throttle observations: they are accumulated, read-only diagnostics; package counters require deduplication by physical package ID; they cannot be presented as live temperature, current throttle state, or cause attribution. The method inventory now includes display, CPU and policy-diagnostics methods.
- Defined `docs/mutation-authorization.md`: bind authorization to the original D-Bus sender; keep reads unprivileged; use exact per-action Polkit IDs; require a separate narrow broker or an existing provider that preserves caller identity; return observed post-operation values; and keep CPU/RAPL, GMUX, PCI power, and raw SMC writes unsupported until their ownership/safety gates are met. Updated architecture and packaging contracts. No mutation endpoint or Polkit policy is installed today.
- Implemented the first provider-owned action in build-tree `macctl`: `power profile <name>` calls power-profiles-daemon directly as the user, checks `NameHasOwner` without activating it, validates the exact name against bounded `Profiles`, makes the standard `Properties.Set`, and confirms `ActiveProfile` readback. This avoids adding a maccontrold mutation endpoint or confusing the daemon service UID with the caller. Synthetic private-bus tests cover applied/readback success, unsupported profile, provider readback mismatch, invalid input, the legacy alias, and absent provider. No physical policy service was contacted.
- Added end-to-end synthetic private-bus tests that invoke the actual macctl executable with `DBUS_SYSTEM_BUS_ADDRESS` pointed only at the fixture. They verify the JSON schema/result, observed property change, unsupported-profile exit code, and incomplete-command usage exit code. Human and JSON output contracts are documented.
- The profile client also returns the current advertised active profile without issuing a redundant `Properties.Set`; a synthetic call counter verifies the idempotent path.
- Normal, GCC `-fanalyzer`, and ASan/UBSan/LeakSanitizer suites pass 16/16. Read-only host package inspection found no installed power-profiles-daemon or matching Polkit action; provider denial/prompt behavior remains unqualified across supported distro versions. No physical PPD service was contacted.
- Reviewed Debian power-profiles-daemon 0.12 source: its `ActiveProfile` property setter calls `check_action_permission` for `net.hadess.PowerProfiles.switch-profile`, passing the original D-Bus sender. The direct macctl request preserves this identity. Distribution action defaults and actual authentication-agent prompts still need package-level qualification; the host has no PPD installed, so none was run.
- DESTDIR staging after the CLI change still installs only `maccontrold`, its D-Bus XML/policy/activation files, the systemd unit, and sysusers entry under `/usr`; `macctl` remains build-tree-only and does not collide with macfand's client. `xmllint` passes on staged D-Bus XML/policy. No host installation or service activation occurred.

## Mixed-DPI topology observation checkpoint (2026-12-13)

- The optional RandR 1.5 snapshot now carries the server-reported physical monitor dimensions as additive `reported-physical-width-mm` and `reported-physical-height-mm` properties. When dimensions and logical pixel geometry produce estimates within a plausibility range, the API also emits `estimated-dpi-x` and `estimated-dpi-y`.
- These values are explicitly estimates from X server/DDX/EDID-reported size, not calibrated panel density or toolkit scale. The session display contract distinguishes RandR geometry from Xft DPI, toolkit/compositor scale, and application resampling. No automatic scaling policy is inferred.
- Synthetic topology tests cover plausible Retina-like geometry, unavailable physical size, implausible dimensions, and variant serialization. `CCACHE_DISABLE=1 ninja -C /tmp/maccontrold-build`, corresponding analyzer and sanitizer builds, and all three Meson suites passed 16/16. ASan/UBSan ran with LeakSanitizer enabled.
- The complete mixed-DPI task remains open: discover global Xft/toolkit settings via separate session sources, identify any reliable scale/resampling evidence, and qualify real RandR behavior with Xvfb or another isolated X server. Xvfb is absent; no live X display or user configuration was accessed.
- No hardware controls, host services, package installation, or active display state were touched.
- Follow-up CLI coverage invokes the actual build-tree `macctl power profile balanced` against the private synthetic provider and checks the exact human-readable output; normal, analyzer and leak-enabled ASan/UBSan suites pass 16/16 after this addition.
- The MacApplet and suite integration contracts now require reported DPI estimates to remain advisory, keep Xft/toolkit/compositor scaling as separate observations, and distinguish active mode dimensions from monitor geometry without asserting resampling cause.
- Reviewed MacOverview development checkpoint [`baa257a`](https://github.com/ablakely/mac-overview/commit/baa257a36be135a71881f24bfcb2c290f0f6342f): its i3 IPC remains its workspace/output authority and optional Picom/XComposite snapshots remain separate from maccontrold RandR data. MacConnect's concrete logical-display API is not present here; keep the cross-project coordination item open until that contract is available.
- The disposable RandR helper now reads `XResourceManagerString` under its existing process boundary and reports a bounded `global-xft-dpi` value only when the Xrm database contains a valid `Xft.dpi` resource. Synthetic tests cover valid, missing, malformed, non-finite and oversized resource strings. This records global Xft configuration only; per-toolkit overrides and effective application scaling remain unknown.
- On RandR 1.3+ paths, the helper also reports whether each active output's current CRTC transform matrix is identity. Synthetic XRandR stubs cover both identity and non-identity transforms. This is server transform evidence only, not proof of application resampling or native per-monitor UI scale.
- Following the transform-state addition, the complete normal, GCC analyzer, and ASan/UBSan/LeakSanitizer suites pass 16/16 each. The test helper remains build-only and synthetic; no live X server was opened.
- Reconciled additional already-committed local service regression cases into this branch: synthetic D-Bus/sysfs coverage includes CPU frequency/EPP and RAPL observations, accumulated throttle counters, battery threshold readback, switcheroo/UPower providers, backlight, possible policy conflicts, and pending-provider teardown. These cases ran as part of the 16/16 normal, analyzer, and sanitizer service suite.
- Extracted the XRandR helper-to-variant assembly into `mc_session_display_probe_snapshot()`. The synthetic RandR fixture now exercises that exact production assembly path and verifies the final dictionary includes both global Xft DPI and CRTC transform state. Normal, analyzer and leak-enabled ASan/UBSan suites all pass 16/16; no X server connection is made by the fixture.
- After this addition, normal, GCC `-fanalyzer`, and ASan/UBSan with LeakSanitizer enabled each pass all 16 Meson tests; `git diff --check` passes. The XRandR helper itself was tested through stubs and the resource parser with synthetic strings. It was not run against a real display.
- Next: qualify provider authorization behavior in a disposable distribution environment, then identify the next provider-owned action. Battery threshold writes still need a separate narrow broker decision. XCB async lifecycle and Xvfb event delivery remain separate follow-up items.

## Unified macctl power-profile integration (2026-12-13)

- The owner-authorized macfand `dev-applesmc-hwmon-safety` branch now includes `macctl power profile NAME` in its existing unified client. The command validates the active provider's advertised profile list, calls standard `Properties.Set` directly with interactive authorization permitted, and confirms the effective `ActiveProfile`; it keeps caller identity and does not route provider policy through maccontrold.
- macfand's private synthetic provider tests cover current and legacy service names, missing provider, invalid/unadvertised names, duplicate/malformed lists, denied mutation, idempotent active profile, successful readback, and readback mismatch. Normal, ASan/UBSan, and GCC analyzer focused suites pass. Desktop authorization-agent prompts and installed distribution policy remain unqualified.
- Keep the maccontrold `macctl` prototype build-tree-only and avoid installing a duplicate client. Cross-project API and package ownership remain coordinated through the current macfand integration contract.

## Meson child-process dependency qualification (2026-12-13)

- A clean ASan build exposed that several tests spawn build-tree executables by compiled path, but Meson did not know those test dependencies. The child binaries were present in long-lived build directories and absent from fresh ones. This affected the session lifecycle helper, the `macctl` power-profile subprocess, and both isolated display-probe fixture tests.
- Added those executables to each Meson test's `depends` list, so `meson test` builds them reliably from a clean build directory. The session lifecycle fixture now reports a useful diagnostic if it cannot spawn its child.
- Validation from fresh or reconfigured build directories: normal tests pass 19/19; ASan/UBSan tests pass 19/19 with `ASAN_OPTIONS=detect_leaks=0` (LeakSanitizer process tracing is unavailable in this isolated environment); GCC `-fanalyzer` tests pass 19/19. The private-bus service and reconnect smokes also pass, including 200 concurrent read-only requests and recovery after bus restart. A first run without temporary-socket permission timed out in private-bus tests; rerunning with test-only permission passed.
- The service smoke read DMI/CPU/kernel/memory inventory from the host through the read-only API. No hardware controls, host service, user display, or physical fan interface were changed or accessed. `mbpfan` remains the physical cooling owner. Xvfb remains unavailable, so current live RandR/XSETTINGS behavior is unqualified.
- Staged a fresh Meson build and found its implicit `/usr/local` prefix contradicted the documented package layout. The project now defaults to `/usr`; a clean DESTDIR install contains exactly the daemon, D-Bus XML/activation/policy, systemd unit and sysusers file under `/usr`. `xmllint` validates the staged XML/policy, and `systemd-analyze verify --root` passes using disposable D-Bus dependency stubs. No files were installed into the host.
- Next: continue read-only session display qualification when a disposable X server is available; meanwhile review API caching/freshness and staged package permissions, then continue provider capability work without adding mutations whose ownership is unproven.
