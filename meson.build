# SPDX-License-Identifier: GPL-3.0-or-later

project(
  'lunduke-system-monitor',
  'cpp',
  version: '1.1.0',
  license: 'GPL-3.0-or-later',
  meson_version: '>=0.56.0',
  default_options: [
    'cpp_std=c++17',
    'warning_level=2',
    'werror=true',
  ],
)

gtkmm = dependency('gtkmm-3.0', version: '>=3.24', include_type: 'system')
glibmm = dependency('glibmm-2.4', include_type: 'system')
thread_dep = dependency('threads')

inc = include_directories('src')

core_src = files(
  'src/parse.cpp',
  'src/format.cpp',
  'src/sample.cpp',
  'src/actions.cpp',
  'src/settings.cpp',
  'src/args.cpp',
)

test_parse = executable(
  'test_parse',
  'tests/test_parse.cpp',
  core_src,
  include_directories: inc,
  cpp_args: ['-DFIXTURE_DIR="@0@"'.format(meson.current_source_dir() / 'tests/fixtures')],
  dependencies: [glibmm],
)
test('parsers', test_parse, timeout: 60)

test_sampler = executable(
  'test_sampler',
  'tests/test_sampler.cpp',
  'src/sampler.cpp',
  core_src,
  include_directories: inc,
  dependencies: [glibmm, thread_dep],
)
test('sampler', test_sampler, timeout: 150)

test_draw = executable(
  'test_draw',
  'tests/test_draw.cpp',
  'src/draw.cpp',
  include_directories: inc,
  dependencies: [gtkmm],
)
test('history-draw', test_draw, timeout: 30)

app_src = files(
  'src/main.cpp',
  'src/window.cpp',
  'src/sampler.cpp',
  'src/draw.cpp',
  'src/page_overview.cpp',
  'src/page_cpu.cpp',
  'src/page_memory.cpp',
  'src/page_network.cpp',
  'src/page_processes.cpp',
)

monitor = executable(
  'lunduke-system-monitor',
  app_src,
  core_src,
  include_directories: inc,
  dependencies: [gtkmm, glibmm, thread_dep],
  install: true,
)

lsan = 'LSAN_OPTIONS=suppressions=' + meson.project_source_root() / 'tests/lsan.supp'
xdotool = find_program('xdotool', required: false)
openbox = find_program('openbox', required: false)
xfwm4 = find_program('xfwm4', required: false)
# The exercise drives keys through a window manager. Without one, bare Xvfb
# never focuses the window and xdotool fails, so skip the test instead.
if xdotool.found() and (openbox.found() or xfwm4.found())
  test(
    'exercise',
    find_program('sh'),
    args: [meson.current_source_dir() / 'tests/exercise.sh', monitor.full_path()],
    timeout: 60,
    is_parallel: false,
    env: [lsan],
  )
endif
test(
  'ui-smoke',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/ui_smoke.sh', monitor.full_path()],
  timeout: 60,
  is_parallel: false,
  env: [lsan],
)

snapshot_test = executable(
  'test_snapshot_dialog',
  [
    'tests/test_snapshot_dialog.cpp',
    'src/window.cpp',
    'src/sampler.cpp',
    'src/draw.cpp',
    'src/page_overview.cpp',
    'src/page_cpu.cpp',
    'src/page_memory.cpp',
    'src/page_network.cpp',
    'src/page_processes.cpp',
    core_src,
  ],
  include_directories: inc,
  dependencies: [gtkmm, glibmm, thread_dep],
)
test(
  'snapshot-dialog',
  find_program('sh'),
  args: [meson.current_source_dir() / 'tests/snapshot_dialog.sh', snapshot_test.full_path()],
  timeout: 60,
  is_parallel: false,
  env: [lsan],
)

install_data(
  'data/org.lunduke.SystemMonitor.desktop',
  install_dir: get_option('datadir') / 'applications',
)
install_data(
  'data/org.lunduke.SystemMonitor.metainfo.xml',
  install_dir: get_option('datadir') / 'metainfo',
)
install_data(
  'data/icons/hicolor/scalable/apps/org.lunduke.SystemMonitor.svg',
  install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
)
foreach size : ['16', '22', '24', '32', '48', '64', '128', '256', '512']
  install_data(
    'data/icons/hicolor/@0@x@0@/apps/org.lunduke.SystemMonitor.png'.format(size),
    install_dir: get_option('datadir') / 'icons/hicolor/@0@x@0@/apps'.format(size),
  )
endforeach
install_man('data/lunduke-system-monitor.1')
