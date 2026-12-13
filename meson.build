project('maccontrold', 'c', version: '0.1.0',
  default_options: ['c_std=c11', 'warning_level=3', 'werror=true',
                    'prefix=/usr'])

glib_dep = dependency('glib-2.0', version: '>=2.70')
gio_dep = dependency('gio-2.0', version: '>=2.70')
gio_unix_dep = dependency('gio-unix-2.0', version: '>=2.70')
inc = include_directories('include')

service_lib = static_library('maccontrold-service',
  ['src/service.c', 'src/platform.c', 'src/observation.c', 'src/graphics.c',
   'src/switcheroo.c', 'src/upower.c', 'src/display.c',
   'src/power_profiles.c', 'src/cpu_power.c', 'src/battery.c',
   'src/policy_services.c'],
  include_directories: inc,
  dependencies: [glib_dep, gio_dep])

executable('maccontrold', 'src/main.c', install: true,
  include_directories: inc, link_with: service_lib,
  dependencies: [glib_dep, gio_dep, gio_unix_dep])

power_profile_client_lib = static_library('maccontrold-power-profile-client',
  ['src/power_profile_client.c'], dependencies: [glib_dep, gio_dep],
  install: false)
macctl_executable = executable('macctl', 'src/macctl.c', install: false,
  include_directories: inc, link_with: power_profile_client_lib,
  dependencies: [glib_dep, gio_dep])
test_power_profile_client = executable('test-maccontrold-power-profile-client',
  'tests/test_power_profile_client.c', link_with: power_profile_client_lib,
  include_directories: include_directories('src'),
  dependencies: [glib_dep, gio_dep],
  c_args: ['-DMC_MACCTL_PATH="' + macctl_executable.full_path() + '"'])
test('power profile client validation and readback', test_power_profile_client,
  timeout: 20, depends: [macctl_executable])

test_service = executable('test-maccontrold-service',
  'tests/test_service.c', include_directories: inc, link_with: service_lib,
  dependencies: [glib_dep, gio_dep],
  c_args: ['-DMC_SOURCE_DIR="' + meson.project_source_root() + '"'])
test_environment = []
if get_option('b_sanitize') != 'none'
  test_environment += ['MC_SKIP_PROVIDER_DBUS=1']
endif
test('service API and read-only platform snapshot', test_service,
  timeout: 30, env: test_environment)

install_data('data/org.maccontrol.Maccontrold1.xml',
  install_dir: join_paths(get_option('datadir'), 'dbus-1', 'interfaces'))
install_data('data/system/org.maccontrol.Maccontrold1.service',
  install_dir: join_paths(get_option('datadir'), 'dbus-1', 'system-services'))
install_data('data/system/org.maccontrol.Maccontrold1.conf',
  install_dir: join_paths(get_option('datadir'), 'dbus-1', 'system.d'))
install_data('data/system/maccontrold.service',
  install_dir: join_paths(get_option('libdir'), 'systemd', 'system'))
install_data('data/system/maccontrold.sysusers',
  install_dir: join_paths(get_option('libdir'), 'sysusers.d'),
  rename: 'maccontrold.conf')

subdir('session')
