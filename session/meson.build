session_identity_lib = static_library('maccontrold-session-identity',
  ['session_identity.c'],
  include_directories: include_directories('.'),
  dependencies: [glib_dep, gio_dep],
  install: false)

test_session_identity = executable('test-maccontrold-session-identity',
  'test_session_identity.c',
  include_directories: include_directories('.'),
  link_with: session_identity_lib,
  dependencies: [glib_dep, gio_dep])
test('session display identity encoding', test_session_identity,
  timeout: 10)

session_identity_policy_lib = static_library(
  'maccontrold-session-identity-policy', ['session_identity_policy.c'],
  include_directories: include_directories('.'),
  link_with: session_identity_lib, dependencies: [glib_dep, gio_dep])
test_session_identity_policy = executable(
  'test-maccontrold-session-identity-policy',
  'test_session_identity_policy.c', include_directories: include_directories('.'),
  link_with: [session_identity_policy_lib, session_identity_lib],
  dependencies: [glib_dep, gio_dep])
test('session display identity policy', test_session_identity_policy,
  timeout: 10)

topology_lib = static_library('maccontrold-session-topology',
  ['topology.c'], include_directories: include_directories('.'),
  dependencies: [glib_dep, gio_dep])
test_topology = executable('test-maccontrold-session-topology',
  'test_topology.c', include_directories: include_directories('.'),
  link_with: topology_lib, dependencies: [glib_dep, gio_dep])
test('session display topology validation', test_topology, timeout: 10)

topology_variant_lib = static_library('maccontrold-session-topology-variant',
  ['topology_variant.c'], include_directories: include_directories('.'),
  link_with: topology_lib, dependencies: [glib_dep, gio_dep])
test_topology_variant = executable('test-maccontrold-session-topology-variant',
  'test_topology_variant.c', include_directories: include_directories('.'),
  link_with: topology_variant_lib, dependencies: [glib_dep, gio_dep])
test('session display topology D-Bus serialization', test_topology_variant,
  timeout: 10)

session_service_lib = static_library('maccontrold-session-service',
  ['session_service.c', 'session_identity.c'],
  include_directories: include_directories('.'),
  link_with: topology_variant_lib,
  dependencies: [glib_dep, gio_dep])
test_session_service = executable('test-maccontrold-session-service',
  'test_session_service.c',
  include_directories: include_directories('.'),
  link_with: session_service_lib,
  dependencies: [glib_dep, gio_dep],
  c_args: ['-DMC_SOURCE_DIR="' + meson.project_source_root() + '"'])
test('session display D-Bus service', test_session_service, timeout: 20)

session_supervisor_lib = static_library('maccontrold-session-supervisor',
  ['session_supervisor.c'], include_directories: include_directories('.'),
  link_with: session_service_lib, dependencies: [glib_dep, gio_dep])
test_session_supervisor = executable('test-maccontrold-session-supervisor',
  'test_session_supervisor.c', include_directories: include_directories('.'),
  link_with: [session_supervisor_lib, session_service_lib],
  dependencies: [glib_dep, gio_dep])
test('session display bus supervisor', test_session_supervisor, timeout: 20)

session_worker_lib = static_library('maccontrold-session-worker',
  ['session_worker.c'], include_directories: include_directories('.'),
  dependencies: [glib_dep, gio_dep])
test_session_worker = executable('test-maccontrold-session-worker',
  'test_session_worker.c', include_directories: include_directories('.'),
  link_with: session_worker_lib, dependencies: [glib_dep, gio_dep])
test('session display query worker', test_session_worker, timeout: 10)

session_probe_lib = static_library('maccontrold-session-probe',
  ['session_probe.c'], include_directories: include_directories('.'),
  dependencies: [glib_dep, gio_dep])

refresh_coalescer_lib = static_library('maccontrold-session-refresh-coalescer',
  ['refresh_coalescer.c'], include_directories: include_directories('.'),
  dependencies: [glib_dep])
test_refresh_coalescer = executable('test-maccontrold-session-refresh-coalescer',
  'test_refresh_coalescer.c', include_directories: include_directories('.'),
  link_with: refresh_coalescer_lib, dependencies: [glib_dep])
test('session display refresh coalescing', test_refresh_coalescer, timeout: 10)

query_controller_lib = static_library('maccontrold-session-query-controller',
  ['query_controller.c'], include_directories: include_directories('.'),
  link_with: refresh_coalescer_lib, dependencies: [glib_dep])
test_query_controller = executable('test-maccontrold-session-query-controller',
  'test_query_controller.c', include_directories: include_directories('.'),
  link_with: query_controller_lib, dependencies: [glib_dep])
test('session display query deadlines', test_query_controller, timeout: 10)

session_display_pipeline_lib = static_library(
  'maccontrold-session-display-pipeline', ['session_display_pipeline.c'],
  include_directories: include_directories('.'),
  link_with: [session_service_lib, query_controller_lib, session_worker_lib],
  dependencies: [glib_dep, gio_dep])
test_session_display_pipeline = executable(
  'test-maccontrold-session-display-pipeline',
  'test_session_display_pipeline.c', include_directories: include_directories('.'),
  link_with: [session_display_pipeline_lib, session_service_lib,
              query_controller_lib, session_worker_lib],
  dependencies: [glib_dep, gio_dep])
test('session display cache pipeline', test_session_display_pipeline,
  timeout: 20)

test_session_runtime = executable('test-maccontrold-session-runtime',
  'test_session_runtime.c', include_directories: include_directories('.'),
  link_with: [session_supervisor_lib, session_display_pipeline_lib],
  dependencies: [glib_dep, gio_dep])
test('session supervisor and display pipeline lifecycle', test_session_runtime,
  timeout: 20)

xrandr_dep = dependency('xrandr', required: false)
xcb_randr_dep = dependency('xcb-randr', required: false)
if xcb_randr_dep.found()
  xcb_dep = dependency('xcb', required: true)
  session_randr_events_lib = static_library('maccontrold-session-randr-events',
    ['randr_events.c'], include_directories: include_directories('.'),
    dependencies: [glib_dep, gio_dep, gio_unix_dep, xcb_dep, xcb_randr_dep],
    install: false)
  test_randr_events = executable('test-maccontrold-session-randr-events',
    'test_randr_events.c', include_directories: include_directories('.'),
    link_with: session_randr_events_lib,
    dependencies: [glib_dep, gio_dep, gio_unix_dep, xcb_dep, xcb_randr_dep])
  test('session RandR event classification', test_randr_events, timeout: 10)
  if xrandr_dep.found()
    x11_dep = dependency('x11', required: true)
    test_randr_events_xvfb = executable(
      'test-maccontrold-session-randr-events-xvfb',
      '../tests/test_randr_event_xvfb.c',
      include_directories: include_directories('.'),
      link_with: [session_randr_events_lib, session_display_pipeline_lib,
                  session_service_lib, query_controller_lib,
                  session_worker_lib],
      dependencies: [glib_dep, gio_dep, xcb_dep, xcb_randr_dep, xrandr_dep,
                     x11_dep],
      build_by_default: true)
  endif
endif

if xrandr_dep.found()
  x11_dep = dependency('x11', required: true)
  session_xrandr_lib = static_library('maccontrold-session-xrandr',
    ['xrandr_snapshot.c', 'xsettings.c'],
    include_directories: include_directories('.'),
    dependencies: [glib_dep, gio_dep, xrandr_dep, x11_dep],
    link_with: topology_lib,
    install: false)
  test_xrandr = executable('test-maccontrold-session-xrandr',
    ['test_xrandr_snapshot.c', 'session_display_probe.c'],
    include_directories: include_directories('.'),
    link_with: [session_xrandr_lib, topology_lib, topology_variant_lib],
    dependencies: [glib_dep, gio_dep, xrandr_dep])
  test('session RandR snapshot synthetic API', test_xrandr, timeout: 10)

  xsettings_lib = static_library('maccontrold-session-xsettings',
    ['xsettings.c'], include_directories: include_directories('.'),
    dependencies: [glib_dep, gio_dep], install: false)
  test_xsettings = executable('test-maccontrold-session-xsettings',
    'test_xsettings.c', include_directories: include_directories('.'),
    link_with: xsettings_lib, dependencies: [glib_dep, gio_dep, x11_dep])
  test('session XSETTINGS parser', test_xsettings, timeout: 10)

  session_display_probe = executable('maccontrold-session-display-probe',
    ['session_display_probe_main.c', 'session_display_probe.c'],
    include_directories: include_directories('.'),
    link_with: [session_xrandr_lib, topology_variant_lib, session_probe_lib],
    dependencies: [glib_dep, gio_dep, xrandr_dep, x11_dep], install: false,
    build_by_default: true)
  test_xsettings_probe = executable('test-maccontrold-session-xsettings-probe',
    '../tests/test_xsettings_probe.c',
    include_directories: include_directories('.'),
    link_with: session_xrandr_lib,
    dependencies: [glib_dep, gio_dep, xrandr_dep, x11_dep],
    c_args: ['-DMC_XSETTINGS_PROBE_PATH="' +
      session_display_probe.full_path() + '"'], build_by_default: true)
  systemd_dep = dependency('libsystemd', required: false)
  if systemd_dep.found()
    session_executable_links = [session_display_pipeline_lib,
      session_supervisor_lib, session_service_lib, query_controller_lib,
      session_worker_lib, session_probe_lib, session_identity_policy_lib,
      session_identity_lib]
    session_executable_deps = [glib_dep, gio_dep, gio_unix_dep, systemd_dep]
    session_executable_args = ['-DMC_SESSION_DISPLAY_PROBE_PATH="' +
      join_paths(get_option('prefix'), get_option('libexecdir'),
                 'maccontrold-session-display-probe') + '"']
    if xcb_randr_dep.found()
      session_executable_links += [session_randr_events_lib]
      session_executable_deps += [xcb_dep, xcb_randr_dep]
      session_executable_args += ['-DMC_SESSION_HAVE_RANDR_WATCHER=1']
    endif
    executable('maccontrold-session', 'session_main.c',
      include_directories: include_directories('.'),
      link_with: session_executable_links,
      dependencies: session_executable_deps,
      c_args: session_executable_args, install: false,
      build_by_default: true)
    session_main_test_args = ['-DMC_SESSION_DISPLAY_PROBE_PATH="' +
      session_display_probe.full_path() + '"']
    if xcb_randr_dep.found()
      session_main_test_args += ['-DMC_SESSION_HAVE_RANDR_WATCHER=1']
    endif
    session_main_test = executable('test-maccontrold-session-main',
      ['session_main.c', 'test_logind_shim.c'],
      include_directories: include_directories('.'),
      link_with: session_executable_links,
      dependencies: session_executable_deps,
      c_args: session_main_test_args, install: false, build_by_default: true)
    test_session_main = executable('test-maccontrold-session-main-lifecycle',
      'test_session_main.c', dependencies: [glib_dep, gio_dep],
      c_args: ['-DMC_SESSION_MAIN_PATH="' + session_main_test.full_path() +
               '"'])
    test('session executable identity and lifecycle', test_session_main,
      timeout: 15, depends: [session_main_test])
  endif
  test_probe_child = executable('test-maccontrold-session-probe-child',
    'test_session_probe_child.c', dependencies: [glib_dep])
  test_session_probe = executable('test-maccontrold-session-probe',
    'test_session_probe.c', include_directories: include_directories('.'),
    link_with: [session_probe_lib, session_worker_lib],
    dependencies: [glib_dep, gio_dep],
    c_args: ['-DMC_PROBE_FIXTURE_PATH="' + test_probe_child.full_path() + '"'])
  test('session display isolated probe protocol', test_session_probe,
    timeout: 15, depends: [test_probe_child])
  test_session_probe_pipeline = executable(
    'test-maccontrold-session-probe-pipeline',
    'test_session_probe_pipeline.c', include_directories: include_directories('.'),
    link_with: [session_display_pipeline_lib, session_service_lib,
                query_controller_lib, session_worker_lib, session_probe_lib],
    dependencies: [glib_dep, gio_dep],
    c_args: ['-DMC_PROBE_FIXTURE_PATH="' + test_probe_child.full_path() + '"'])
  test('session display probe pipeline', test_session_probe_pipeline,
    timeout: 20, depends: [test_probe_child])
endif
