project(
  'aurel-screenshot',
  'c',
  version: '0.1.0',
  license: 'GPL-2.0-or-later',
  meson_version: '>=0.56.0',
  default_options: ['c_std=gnu11', 'warning_level=2'])

gtk = dependency('gtk+-3.0', version: '>=3.24')
math = meson.get_compiler('c').find_library('m', required: true)
gdk_x11 = dependency('gdk-x11-3.0', version: '>=3.24')
x11 = dependency('x11')
xi = dependency('xi')
xext = dependency('xext')
cairo = dependency('cairo')
cairo_xlib = dependency('cairo-xlib')
xfceui = dependency('libxfce4ui-2')
xfixes = dependency('xfixes', required: false)
canberra = dependency('libcanberra')

capture_args = []
capture_deps = [gtk, gdk_x11, x11, xi, xext, cairo, cairo_xlib, xfceui, canberra]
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

editor_sources = files(
  'src/editor/annotations/annotation.c',
  'src/editor/history/editor-history.c',
  'src/editor/tools/pen-tool.c',
  'src/editor/tools/highlighter-tool.c',
  'src/editor/tools/selection-tool.c',
  'src/editor/tools/shapes-tool.c',
  'src/editor/tools/eraser-tool.c',
  'src/editor/tools/crop-tool.c',
  'src/editor/editor-document.c',
  'src/editor/editor-canvas.c',
  'src/editor/editor-export.c',
  'src/editor/editor-window.c',
  'src/services/clipboard-service.c',
)

editor_lib = static_library(
  'aurel-editor',
  editor_sources,
  dependencies: [gtk, cairo, math],
  install: false)

executable(
  'aurel-screenshot',
  ['src/main.c', 'src/services/countdown.c', 'src/services/capture-feedback.c', 'src/capture/screenshooter-compat.c', capture_sources],
  link_with: editor_lib,
  dependencies: capture_deps,
  c_args: capture_args,
  install: true)

install_data('data/org.aurel.Screenshot.desktop',
  install_dir: get_option('datadir') / 'applications')
