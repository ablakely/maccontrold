# MacControl session display API

Status: API contract, isolated read-only GDBus module, worker/cache pipeline,
logind identity gate, optional XCB RandR event watcher, and prospective session
daemon executable. The daemon and disposable Xlib probe build but are not
installed or run. Display mutation, i3 integration, and host deployment are
not implemented.

## Ownership and trust boundary

Display enumeration and settings belong to the logged-in graphical session. They must not be added to the privileged/system `org.maccontrol.Maccontrold1` object. The build-only `maccontrold-session` process runs as the desktop user, opens only that session's X display, and exposes a separate user-bus API. It does not accept or forward `DISPLAY`, `XAUTHORITY`, paths, or shell commands from D-Bus clients.

One process instance is scoped to one graphical logind session. Its well-known bus name uses a bounded, reversible encoding of the session ID (prefix `S_`, followed by the session ID's lowercase hexadecimal bytes), so two graphical sessions for one UID cannot claim the same name. The daemon verifies that its session ID belongs to its UID and is a graphical session before opening X11. It never exports session credentials or the X authority path. On session stop, display loss, or bus loss it drops its X connection and cached topology. A replacement session starts a fresh instance and cache.

The build-only session daemon validates the current PID's logind session, UID,
active state and session type before starting its bus supervisor. It also requires
`XDG_SESSION_ID` to match logind's process session and a nonempty `DISPLAY`.
It accepts `x11` sessions and `tty` sessions where Xorg was started from that
TTY, which supports the current `startx` style setup. It does not accept
Wayland-only sessions. The helper executable is not run if these checks fail.
The prospective user unit is not installed; a `startx` integration must ensure
the user service process inherits `DISPLAY`, `XAUTHORITY` and `XDG_SESSION_ID`
from the active graphical launch, or fail closed without probing another
session's display.

Initial access is read-only. Ordinary clients use their per-user session bus and need no root or Polkit. The D-Bus peer UID is checked against the daemon UID; the target session is the instance encoded by the service name. Do not treat possession of a user-bus name as authorization for mutations. Any future setting operation needs a separately reviewed per-session authorization and rollback design.

## API major 1

For session ID `c2`, for example:

```text
Bus name:    org.maccontrol.Maccontrold.Session.S_6332
Object path: /org/maccontrol/Maccontrold/Session
Interface:   org.maccontrol.Maccontrold.Session1
```

The bus-name encoding is stable for a session ID and bounded to 128 hexadecimal characters. Session IDs remain local routing identifiers and are not included in the topology response.

Methods:

```text
GetVersion()          -> (ss)       # daemon version, API major
GetCapabilities()     -> (as)       # session.display-xrandr-read, etc.
GetDisplayTopology()  -> (a{sv})    # cached topology and provider health
```

The current session-service module registers these three read-only methods on
the supplied user-bus connection. It requests the session-specific well-known
name without queueing, limits pending credential checks to 64, checks each
caller asynchronously with the bus's `GetConnectionUnixUser` method before
replying, and uses
`org.maccontrol.Error.Unauthorized`, `org.maccontrol.Error.ProviderUnavailable`
and `org.maccontrol.Error.Internal` for its stable failure classes. The method
layer is private-bus tested with multiple session IDs, duplicate ownership,
stale/unavailable cache data, malformed parameters, 96 concurrent plus 200
sequential read-only requests, connection loss, service recreation and UID
mismatch at service construction. The module does not reconnect by itself; the
session supervisor discards it on bus loss and instantiates it again on a usable
user bus. Its constructor is bounded but synchronous (at most one second for
name acquisition), so it must run during startup outside any latency-sensitive
display or policy loop.

All service construction, cache publication, request handling and teardown are
currently expected on one GLib main context. A future worker may publish only
by marshalling its completed immutable snapshot back to that context. The
module is per-session and unprivileged; it rejects root execution and requires
the configured session UID to equal its effective UID. These checks do not
prove that the process belongs to the named logind session. The build-only
executable separately validates the current PID's session ID, UID, active
state and graphical session type through logind before opening a display
connection.

The session supervisor now obtains the user-bus address asynchronously,
connects using a dedicated GDBus connection, and retries with exponential
backoff bounded by caller-supplied limits (production should use 1,000 to
30,000 milliseconds). Connection establishment is cancelled after two seconds. It drops
service ownership on bus loss and registers a fresh service instance after
reconnection. Private-bus tests cover startup without a bus, bus restart, and
name re-registration. A combined private-bus lifecycle test now wires the
supervisor's online/offline callback to the display pipeline, publishes a
synthetic snapshot, reads it through `GetDisplayTopology`, drops and restores
the bus, then verifies service detachment and a fresh snapshot from the
replacement service. All 18 Meson tests pass in normal, ASan/UBSan, and GCC
analyzer configurations. This exercises the composition pattern used by the
build-only executable without launching it or bypassing its logind checks. The
existing system daemon remains independent of this user-session component.
The user unit remains a prospective packaging artifact.

A single-flight `GTask` worker primitive now runs provider queries away from
the GLib main context, rejects non-dictionary and over-one-MiB results, reports
cancellation on the main context, and retains callback data until an active
worker drains after teardown. Its fixtures cover single-flight behavior,
cancellation, result validation and safe destruction. The build-only
`maccontrold-session` connects this worker to the isolated XRandR probe; the
system daemon remains independent of this user-session component.

The display pipeline connects invalidation coalescing, the two-second
single-flight deadline controller, the worker, and the cached D-Bus service.
It publishes only current bounded snapshots, cancels work at the deadline, and
rejects results produced against an earlier service connection after bus
reconnection. Callers must clear or replace the borrowed service pointer before
destroying its service object. A private-bus fixture switches service
connections during a delayed query and confirms that only the follow-up result
reaches the replacement service. The optional Xvfb script separately exercises
the real probe and protocol boundary; it is not an installed or hardware-backed
session qualification.

The optional XCB RandR watcher subscribes with checked requests to screen,
CRTC, output, output-property and resource changes. It processes at most 64
queued X events per main-context dispatch and schedules remaining events at
idle priority so event traffic cannot outrank normal service work. A batch
produces one invalidation callback; callers should route it through the
refresh coalescer and keep topology queries in the cancellable worker. Private
Xvfb generates 200 synthetic output-property changes and verifies multiple
bounded callback batches while a 1 ms main-loop timer continues to run. This
also drives the existing display pipeline with a synthetic query worker,
stops Xvfb, verifies that the watcher detects loss, then starts a fresh server
and verifies a new watcher connects.
`maccontrold-session` now uses RandR events for prompt invalidation, retains its
periodic snapshot as a fallback, and retries the watcher every two seconds
after a detected X connection loss. Bus recovery still invalidates the cache
independently. This wiring remains build-only; no session unit is installed.

`GetDisplayTopology` contains separate `monitors`, `outputs`, and `providers` arrays, each `a(sa{sv})`, plus screen geometry and the negotiated RandR version. Keeping RandR monitor objects separate from output connectors preserves clone relationships and virtual monitor objects. Entries include a source-local ID, current geometry, active state, primary state where provided, rotation/reflection, current mode and bounded available modes. Mode properties always include dimensions and `refresh-available`; `refresh-hz` is present only when the server supplies complete, plausible timing data. Missing timing is unavailable, never reported as a zero-Hz mode. On servers that provide CRTC transform queries, outputs may include `current-transform-state` (`identity` or `non-identity`). This reports the RandR transform matrix only; it is evidence of a server-side transform, not proof of application resampling or a complete description of display scaling. RandR 1.5 monitor objects may include `reported-physical-width-mm` and `reported-physical-height-mm`; these are passed through as server-reported values, not treated as calibrated panel measurements. When both are present and the derived values are plausible, `estimated-dpi-x` and `estimated-dpi-y` are included as geometry estimates only. A separately reported `global-xft-dpi` is read from the X resource manager database when available. It is the session's global Xft resource value, not proof of a particular application's effective scale. Neither it nor monitor geometry describes toolkit overrides, compositor scale, or application resampling. Those per-session settings remain separate from physical monitor observations. Connector/provider association is reported only when the server exposes it. Missing EDID or provider data is omitted; raw EDID and serial numbers are not returned. An `output:<RandR-name>` identifier is session-scoped and is not promised to survive reconnect or hardware replacement.

The topology dictionary also contains `provider-state` (`fresh`, `stale`, or `unavailable`) and monotonic `snapshot-age-usec`. If the X server or RandR extension is absent, the method returns a stable provider-unavailable error; it must not fabricate an empty topology that appears to mean no displays exist. RandR 1.5 monitor objects are used when available. Older servers report output/CRTC relationships without pretending they provide equivalent monitor-object semantics. Unknown fields are ignored by clients; new fields and capability IDs are additive within major 1.

## Optional XSETTINGS observations

The isolated XRandR helper additionally reads the screen's `_XSETTINGS_SETTINGS`
property from the `_XSETTINGS_S<N>` selection owner. When present and valid,
the topology dictionary may include `gtk-window-scaling-factor` (`u`) and
`xsettings-xft-dpi` (`d`). These are global GTK/XSETTINGS observations, not
per-monitor application scale or proof that every application honors them.
`Xft/DPI` uses the XSETTINGS registry's 1024-units-per-DPI encoding. The parser
supports both specified byte orders, validates the complete property, and is
bounded to 1 MiB and 4096 records. Missing settings or an owner/property race
are represented by omitted fields. The helper reads the property while holding
a short X server grab; it remains isolated because Xlib connection failures
terminate the probe process. See the [XSETTINGS protocol](https://specifications.freedesktop.org/xsettings/latest/) and
[XSETTINGS registry](https://www.freedesktop.org/specifications/xsettings-registry/).

## Provider process boundary

The X.Org Xlib documentation describes its I/O error handler as fatal when a
server connection fails and states that a returning handler exits the client
process ([XSetIOErrorHandler reference](https://xorg.freedesktop.org/archive/X11R7.5/doc/man/man3/XSetErrorHandler.3.html)). A
display server restart must not terminate the long-lived MacControl session
service. The Xlib snapshot helper therefore runs in the separate
`maccontrold-session-display-probe` child executable, never inside the service
or its worker thread. The parent launches a fixed absolute helper path without a
shell, reads a four-byte little-endian length followed by at most one MiB of
normal-form `a{sv}` data, rejects short/trailing/malformed output, and kills the
probe when its query is cancelled. The helper inherits only the already
validated session process environment and accepts no D-Bus-provided display or
credential arguments. The build-only session executable wires the real helper
through the worker, cache pipeline and per-session D-Bus service. Neither the
executable nor helper is installed by current packages.

Private subprocess fixtures cover valid framing, nonzero exit, oversized,
truncated, malformed and trailing data, plus cancellation that kills a stalled
helper. `tests/run-xrandr-probe-xvfb.sh` verifies a real read-only RandR 1.5
snapshot, explicit RandR absence, connection failure after stopping Xvfb, and
successful recovery against a restarted Xvfb instance. This does not exercise
server loss during an in-flight query, the real system/session service
supervisor, a pre-1.5 X server, or a physical desktop.

An experimental XCB RandR watcher uses a separate connection and only drains
the event queue to invalidate the cache pipeline; it never reads topology or
changes display state. Its event classifier remains independently tested, but
the watcher is not linked into the session executable: initialization calls
XCB extension and version reply helpers that may wait for the server and must
not block the D-Bus main context. The executable therefore relies on its bounded
two-second polling pipeline until an asynchronous, cancellable watcher lifecycle
is implemented and qualified. Actual event subscription and server-restart
behavior still need Xvfb. The XCB core API documents that
`xcb_get_extension_data()` can block when its extension reply has not arrived
([XCB Core API](https://xcb.freedesktop.org/manual/group__XCB__Core__API.html)).

## Bounds and lifecycle

- At most 16 RandR monitors, 64 outputs, 16 providers, and 128 modes per output are returned. Over-limit results fail explicitly instead of truncating silently.
- Names, IDs, model strings, and connector labels are at most 128 UTF-8 bytes each; malformed or overlong server values are omitted with provider diagnostics.
- Initial XRandR queries are bounded to two seconds. The build-only session process polls every two seconds through the debounce/worker pipeline; XCB event invalidation is not yet integrated. Observations are fresh for at most five seconds. Poll callbacks never query topology synchronously in the bus method path.
- Responses remain below 1 MiB and no deeper than 16 nested D-Bus containers. The daemon rejects malformed provider values and reports source error/age without returning stale data as fresh.
- Disconnect or display-server shutdown marks the provider unavailable. Reconnection revalidates the X display and queries a new snapshot. Never reopen another session's display using credentials copied from a client.

No write methods are part of this contract. A later display-apply API needs typed output/mode identities, capability validation, complete preflight, explicit confirmation, a timer-based rollback independent of the caller, and recovery after client exit, X server loss, partial apply, or session termination. It must not silently edit Xorg, i3, Xresources, GTK, or Qt configuration.

## i3 and MacOverview boundary

MacOverview owns workspace navigation and window layout. The session display provider does not issue i3 commands. If a future UI needs workspace/output association, MacOverview obtains it from its own i3 IPC connection and presents that data as a separate provider. i3's IPC `GET_OUTPUTS` and `GET_WORKSPACES` replies are snapshots; subscriptions are a distinct event stream and should use a separate connection from synchronous queries. A workspace can be visible on an output independently of the user's focused workspace. Do not map these logical workspace records into physical monitor records.

This division allows MacApplet to show display topology without depending on i3 or MacOverview and lets MacOverview keep its optional i3 integration. XRandR RandR 1.5 monitor objects, outputs/CRTCs, and GPU providers describe different layers and must remain separately labeled.

## Qualification plan

1. [x] Add a dependency-light synthetic topology validator for monitor/output/provider identity, geometry, mode timings, output membership (including multi-output monitor/clone groupings), bounds, primary selection, rotation/reflection, and missing EDID. It rejects dangling references, duplicate/overlong IDs, malformed rates, integer overflow, and over-limit object counts. It does not query XRandR.
2. Use Xvfb with a disposable X server to test RandR extension/version fallback, topology changes, disconnect/reconnect, coalesced refresh, API bounds, and no display mutation.
3. Test two synthetic session IDs for independent bus-name ownership, reject UID/session mismatch, and verify shutdown removes only that instance.
4. Exercise i3 IPC as a separate non-privileged MacOverview provider; test workspaces on multiple outputs without changing the display service's topology model.
5. Only after synthetic qualification, prepare a separately authorized live read-only comparison against the owner's current XRandR/i3 state. Do not change arrangement, scaling, transforms, modes, or Radeon power state during discovery.

The XRandR 1.5 `GetMonitors` API is exposed by libXrandr through `XRRGetMonitors`; its result is not the same data model as connectors/outputs. See the [libXrandr header contract](https://codebrowser.dev/gtk/include/X11/extensions/Xrandr.h.html) and [xrandr(1) RandR 1.5 options](https://manpages.debian.org/bookworm/x11-xserver-utils/xrandr.1.en.html). Physical size can be absent or estimated by the X server/DDX, so it must not drive scaling automatically. RandR geometry and mode dimensions can identify a size mismatch for investigation, but do not alone establish whether an application or compositor resampled the image. The session's global Xft DPI and toolkit-specific scaling must be discovered from their own session configuration sources. For i3, the official [IPC specification](https://i3wm.org/docs/ipc.html) documents workspace/output replies and event subscriptions.

`session/topology.c` validates provider-supplied records without X11 dependencies. The optional `session/xrandr_snapshot.c` target compiles when libXrandr is available; it collects bounded output/mode records and uses a bounded mode-ID index, RandR 1.5 monitor objects, or a pre-1.5 active-CRTC fallback, then validates the snapshot before exposing it. RandR 1.2 uses `XRRGetScreenResources`; `XRRGetScreenResourcesCurrent` is only used from negotiated 1.3 onward, and `XRRGetMonitors` only from 1.5. Available modes are grouped per output, and active outputs report their current mode plus monitor rotation/reflection. Servers may omit timing data; the API then reports mode dimensions with `refresh-available=false` and omits `refresh-hz`. GPU provider association is not reported. The helper accepts a caller-owned `Display *`, performs no writes, and is not linked into the privileged system daemon. It is a synchronous query helper and must run in the bounded cancellable worker/probe process, not the D-Bus main loop. Synthetic XRandR API stubs exercise RandR 1.2 legacy-resource selection, 1.4 current-resource/CRTC fallback and 1.5 monitor-object path, as well as absent extension, count overflow, malformed timings, dangling output IDs, invalid transforms, current-mode lookup, and cleanup under ASan/UBSan. Private Xvfb verifies the real probe, absent-extension errors, reconnect between requests, and bounded process failure when the X server dies during an in-flight request. The current environment has no Xvfb executable, so the old-server request branch has synthetic but not real-server qualification; live session-provider and older-server fallback qualification remain outstanding.

`session/refresh_coalescer.c` provides a main-context, leading-edge debounce for provider invalidation bursts (1–1000 ms), with cancellation and explicit lifetime cleanup. It schedules one callback for repeated invalidations while that callback is pending. Its caller must keep callbacks on the owning GLib context and must not perform unbounded XRandR work inline; it does not itself provide a worker, timeout, cache, or event subscription. Synthetic tests verify 100 repeated queue requests coalesce to one callback and cancellation suppresses a pending callback.

`session/query_controller.c` adds the single-flight state around that debounce: only one query generation runs at a time, the deadline is capped at two seconds, invalidations during a query schedule one follow-up after the worker drains, and completions arriving after timeout are marked expired. A timed-out query retains the in-flight slot until its worker reports completion, preventing overlapping XRandR workers even if cancellation is delayed. The timeout callback must request worker cancellation; this controller cannot forcibly stop a blocking Xlib request and does not itself own a cache. Synthetic tests cover overlap suppression, in-flight invalidation, deadline firing, expired completion handling, and input bounds. A concrete worker-backed session daemon is still required before claiming bounded display queries.

`session/topology_variant.c` serializes validated records into the proposed `a{sv}` response shape: separate monitor/output/provider arrays, per-output mode lists, primary/transform metadata, screen geometry and freshness. It checks prefixed identifier lengths and rejects serialized responses above 1 MiB. Synthetic tests verify the nested D-Bus signatures, geometry, mode data, identifier bound and response cap. The serializer is connected to the read-only D-Bus service cache through the pipeline; the real Xlib probe is not yet wired into a packaged daemon.
