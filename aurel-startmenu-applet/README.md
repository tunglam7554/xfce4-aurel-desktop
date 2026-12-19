# xfce4-startmenu-plugin

Native XFCE Panel plugin (C + GTK3): Windows 11-style Start Menu with profile header, Favorites / Recent / All Applications tabs, text category tabs, search, and Shut down / Log out buttons.

## Dependencies (Debian / Ubuntu)

```sh
sudo apt install build-essential meson ninja-build pkg-config \
  libgtk-3-dev libxfce4panel-2.0-dev libxfce4ui-2-dev libxfce4util-dev
```
Runtime: `xfce4-panel` (>= 4.14), `xfce4-session`, and a D-Bus session bus (`dbus-user-session` / `dbus-x11`).

## Build and install

To build and install in one step:

```sh
./install.sh
```

The script builds with Meson/Ninja, prompts for administrator access to install the plugin, then restarts the panel when running in a graphical session. To remove the installed plugin:

```sh
./install.sh --uninstall
```

For manual installation:

```sh
meson setup build --prefix=/usr
ninja -C build
sudo ninja -C build install
xfce4-panel -r            # restart the panel to pick up the plugin
```
The module is installed to `<libdir>/xfce4/panel/plugins/libstartmenu.so` (on Debian x86-64: `/usr/lib/x86_64-linux-gnu/xfce4/panel/plugins/`) and the CLI executable is installed to `/usr/bin/xfce-start-menu`.

## Add it to the panel

Right-click the panel > **Panel** > **Add New Items...** > **Start Menu** > Add. Then drag it to where you want it (Panel Preferences > Items).

## Settings

Right-click the Start Menu panel button > **Properties** to configure:
- **Display mode**: List View or Grid View
- **Grid columns**: 2, 3 (default), or 4 columns (active in Grid View)
- **Default startup tab**: Favorites (default), Recent, All Applications, or Last Open Tab
- **Group applications by category**: Show category headings in All Applications (enabled by default)
- **Popup width / height**: Custom dimensions (clamped to current monitor workarea)
- **Application icon size**: 16–64 px (applied consistently in both views)

Settings are persisted to `~/.config/xfce4/panel/startmenu-<id>.rc` and applied dynamically.

## CLI & Keyboard Shortcuts

Control the running panel plugin from a terminal or XFCE shortcut:

```sh
xfce-start-menu          # Toggle the Start Menu popup
xfce-start-menu open     # Open the popup
xfce-start-menu close    # Close the popup
xfce-start-menu toggle   # Toggle the popup visibility
```

To bind a keyboard shortcut in XFCE: open **Settings → Keyboard → Application Shortcuts**, add `xfce-start-menu toggle`, and assign your preferred key combination.

Install xcape then Go to **Session and Startup** add this to bind Super key:
`xcape -e 'Super_L=Alt_L|F2;Super_R=Alt_L|F2'`

## Uninstall

```sh
sudo ninja -C build uninstall
rm ~/.config/xfce4/panel/startmenu-state.ini   # optional: favorites/recent
```

## Debugging

```sh
xfce4-panel -q
PANEL_DEBUG=1 G_MESSAGES_DEBUG=all xfce4-panel   # run in a terminal to see logs
```
See `docs/ARCHITECTURE.md` for design notes.
