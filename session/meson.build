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

xrandr_dep = dependency('xrandr', required: false)
if xrandr_dep.found()
  session_xrandr_lib = static_library('maccontrold-session-xrandr',
    ['xrandr_snapshot.c'],
    include_directories: include_directories('.'),
    dependencies: [glib_dep, gio_dep, xrandr_dep],
    link_with: topology_lib,
    install: false)
  test_xrandr = executable('test-maccontrold-session-xrandr',
    'test_xrandr_snapshot.c',
    include_directories: include_directories('.'),
    link_with: [session_xrandr_lib, topology_lib],
    dependencies: [glib_dep, gio_dep, xrandr_dep])
  test('session RandR snapshot synthetic API', test_xrandr, timeout: 10)
endif
