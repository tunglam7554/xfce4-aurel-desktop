project('xfce4-workspace-overview', 'c',
  version: '0.1.0',
  meson_version: '>=0.56.0',
  default_options: ['c_std=gnu11', 'warning_level=2'])

gtk      = dependency('gtk+-3.0', version: '>=3.24')
panel    = dependency('libxfce4panel-2.0')
xfceutil = dependency('libxfce4util-1.0')
wnck     = dependency('libwnck-3.0', version: '>=40.0')
xfconf   = dependency('libxfconf-0')
gdkx11   = dependency('gdk-x11-3.0')
x11      = dependency('x11')
xcomp    = dependency('xcomposite')
xdamage  = dependency('xdamage')
cairox   = dependency('cairo-xlib')

plugin_dir = get_option('libdir') / 'xfce4' / 'panel' / 'plugins'
desktop_dir = get_option('prefix') / get_option('datadir') / 'xfce4' / 'panel' / 'plugins'

shared_module('workspaceoverview',
  ['src/plugin.c', 'src/overview.c', 'src/workspace.c', 'src/window.c', 'src/utils.c', 'src/thumbnail.c', 'src/drag_drop.c'],
  dependencies: [gtk, panel, xfceutil, wnck, xfconf, gdkx11, x11, xcomp, xdamage, cairox],
  install: true,
  install_dir: plugin_dir)

install_data('data/workspaceoverview.desktop', install_dir: desktop_dir)
