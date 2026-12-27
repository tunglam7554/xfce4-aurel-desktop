project('xfce4-startmenu-plugin', 'c',
  version: '0.1.0',
  license: 'GPL-2.0-or-later',
  meson_version: '>= 0.56.0',
  default_options: ['c_std=gnu11', 'warning_level=2'])

gtk_dep      = dependency('gtk+-3.0', version: '>= 3.22')
gio_unix_dep = dependency('gio-unix-2.0', version: '>= 2.56')
panel_dep    = dependency('libxfce4panel-2.0', version: '>= 4.14')
ui_dep       = dependency('libxfce4ui-2', version: '>= 4.14')
util_dep     = dependency('libxfce4util-1.0')

plugin_sources = files(
  'src/plugin.c',
  'src/menu.c',
  'src/app-model.c',
  'src/storage.c',
  'src/session.c',
  'src/settings.c',
  'src/ipc.c',
)

# XFCE panel loads plugins from <libdir>/xfce4/panel/plugins
plugin_dir  = get_option('prefix') / get_option('libdir') / 'xfce4' / 'panel' / 'plugins'
desktop_dir = get_option('prefix') / get_option('datadir') / 'xfce4' / 'panel' / 'plugins'

shared_module('startmenu', plugin_sources,
  dependencies: [gtk_dep, gio_unix_dep, panel_dep, ui_dep, util_dep],
  c_args: ['-DG_LOG_DOMAIN="xfce4-startmenu-plugin"'],
  name_prefix: 'lib',
  install: true,
  install_dir: plugin_dir)

executable('xfce-start-menu', 'src/cli.c',
  dependencies: [gio_unix_dep],
  install: true)

install_data('data/startmenu.desktop', install_dir: desktop_dir)

# Bundled panel icon (symbolic, recolored by the panel theme)
install_data('data/icons/aurel-startmenu-symbolic.svg',
  install_dir: get_option('prefix') / get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps')
