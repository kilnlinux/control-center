project('kiln-center', 'c',
  version: '0.2.0',
  license: 'MIT',
  meson_version: '>= 0.62',
  default_options: ['c_std=c17', 'warning_level=3', 'buildtype=debugoptimized'])

cc = meson.get_compiler('c')
add_project_arguments(cc.get_supported_arguments([
  '-Wshadow', '-Wformat=2', '-Wstrict-prototypes', '-Wmissing-prototypes',
  '-Wnull-dereference', '-Wundef', '-Wno-unused-parameter',
  # GTK 3 headers use GNU extensions that -Wpedantic flags.
  '-Wno-pedantic', '-Wno-overlength-strings',
  '-DGLIB_VERSION_MIN_REQUIRED=GLIB_VERSION_2_68',
  '-D_DEFAULT_SOURCE',  # lstat, statvfs with -std=c17
]), language: 'c')
add_project_arguments('-DKC_VERSION="@0@"'.format(meson.project_version()), language: 'c')

glib = dependency('glib-2.0', version: '>= 2.68')
gio = dependency('gio-2.0')
gtk = dependency('gtk+-3.0', version: '>= 3.24')

# Everything that talks to Linux, pacman or kiln: no GTK, so tests can link it.
core = static_library('kc-core',
  'src/utils/util.c',
  'src/system/sysinfo.c',
  'src/system/procmem.c',
  'src/system/autostart.c',
  'src/backends/kiln.c',
  'src/backends/pacman.c',
  'src/backends/updates.c',
  dependencies: [glib, gio],
  include_directories: include_directories('src'))
core_dep = declare_dependency(link_with: core,
  include_directories: include_directories('src'), dependencies: [glib, gio])

gnome = import('gnome')
res = gnome.compile_resources('kc-resources', 'resources/kiln-center.gresource.xml',
  source_dir: 'resources', c_name: 'kc')

executable('kiln-center',
  'src/main.c',
  'src/ui/widgets.c',
  'src/pages/dashboard.c',
  'src/pages/software.c',
  'src/pages/lightness.c',
  'src/pages/maintenance.c',
  'src/pages/appearance.c',
  'src/pages/about.c',
  res,
  dependencies: [core_dep, gtk],
  install: true)

install_data('data/org.kilnlinux.Center.desktop', install_dir: get_option('datadir') / 'applications')
install_data('data/kiln-polkit-agent.desktop', install_dir: get_option('sysconfdir') / 'xdg/autostart')

test('parsers', executable('test-parsers', 'tests/test_parsers.c', dependencies: core_dep))
