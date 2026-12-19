project(
  'aurel-screenshot',
  'c',
  version: '0.1.0',
  license: 'GPL-2.0-or-later',
  meson_version: '>=0.56.0',
  default_options: ['c_std=gnu11', 'warning_level=2'])

gtk = dependency('gtk+-3.0', version: '>=3.24')
gdk_x11 = dependency('gdk-x11-3.0', version: '>=3.24')
x11 = dependency('x11')
xi = dependency('xi')
xext = dependency('xext')
cairo = dependency('cairo')
cairo_xlib = dependency('cairo-xlib')
xfceui = dependency('libxfce4ui-2')
xfixes = dependency('xfixes', required: false)

capture_args = []
capture_deps = [gtk, gdk_x11, x11, xi, xext, cairo, cairo_xlib, xfceui]
if xfixes.found()
  capture_args += '-DHAVE_XFIXES=1'
  capture_deps += [xfixes]
endif

capture_sources = files(
  'src/capture/capture_backend.c',
  'src/capture/xfce_x11_backend.c',
  'src/capture/xfce/screenshooter-capture-x11.c',
  'src/capture/xfce/screenshooter-select-x11.c',
  'src/capture/xfce/screenshooter-utils-x11.c',
)

executable(
  'aurel-screenshot',
  ['src/main.c', 'src/capture/screenshooter-compat.c', capture_sources],
  dependencies: capture_deps,
  c_args: capture_args,
  install: true)

install_data('data/org.aurel.Screenshot.desktop',
  install_dir: get_option('datadir') / 'applications')
