project('xfce4-bluetooth-applet', 'c',
  version: '0.1.0',
  meson_version: '>= 0.56',
  default_options: ['c_std=gnu11', 'warning_level=2'])

gtk   = dependency('gtk+-3.0', version: '>= 3.24')
gio   = dependency('gio-2.0', version: '>= 2.56')
panel = dependency('libxfce4panel-2.0', version: '>= 4.16')
xutil = dependency('libxfce4util-1.0')

gnome = import('gnome')
resources = gnome.compile_resources('bt-resources',
  'data/bluetooth-applet.gresource.xml',
  source_dir: 'data', c_name: 'bt_resources')

sources = files(
  'src/bluetooth/bt-client.c',
  'src/ui/bt-popup.c',
  'src/plugin/bt-plugin.c',
)

plugin_dir = get_option('prefix') / get_option('libdir') / 'xfce4' / 'panel' / 'plugins'
desktop_dir = get_option('prefix') / get_option('datadir') / 'xfce4' / 'panel' / 'plugins'

shared_module('xfce4-bluetooth-applet', sources, resources,
  dependencies: [gtk, gio, panel, xutil],
  c_args: ['-DG_LOG_DOMAIN="xfce4-bluetooth-applet"', '-Wno-unused-parameter'],
  install: true,
  install_dir: plugin_dir)

install_data('data/xfce4-bluetooth-applet.desktop.in',
  rename: 'xfce4-bluetooth-applet.desktop',
  install_dir: desktop_dir)
