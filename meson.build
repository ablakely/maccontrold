project('maccontrold', 'c', version: '0.1.0',
  default_options: ['c_std=c11', 'warning_level=3', 'werror=true'])

glib_dep = dependency('glib-2.0', version: '>=2.70')
gio_dep = dependency('gio-2.0', version: '>=2.70')
gio_unix_dep = dependency('gio-unix-2.0', version: '>=2.70')
inc = include_directories('include')

service_lib = static_library('maccontrold-service',
  ['src/service.c', 'src/platform.c', 'src/observation.c'],
  include_directories: inc,
  dependencies: [glib_dep, gio_dep])

executable('maccontrold', 'src/main.c', install: true,
  include_directories: inc, link_with: service_lib,
  dependencies: [glib_dep, gio_dep, gio_unix_dep])

test_service = executable('test-maccontrold-service',
  'tests/test_service.c', include_directories: inc, link_with: service_lib,
  dependencies: [glib_dep, gio_dep],
  c_args: ['-DMC_SOURCE_DIR="' + meson.project_source_root() + '"'])
test('service API and read-only platform snapshot', test_service,
  timeout: 30)

install_data('data/org.maccontrol.Maccontrold1.xml',
  install_dir: join_paths(get_option('datadir'), 'dbus-1', 'interfaces'))
