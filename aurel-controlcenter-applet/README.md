# xfce4-controlcenter-applet

Native XFCE Panel plugin: a GNOME-style Quick Settings popup (C, GTK3, GLib/GIO).
Toggles: **Wi-Fi** (NetworkManager D-Bus), **Bluetooth** (BlueZ D-Bus),
**Night Light** (gammastep/redshift, auto-detected), **Do Not Disturb**
(xfce4-notifyd via xfconf, or dunst via D-Bus, auto-detected).

## Build and install (Debian)
    sudo apt install build-essential pkg-config libxfce4panel-2.0-dev libgtk-3-dev \
                     libxfconf-0-dev libxfce4util-dev
    ./install.sh
    xfce4-panel -r            # reload the panel
Then: right-click panel > Panel > Add New Items > "Control Center".
Uninstall: `sudo make uninstall`.

## Keyboard shortcut

The popup can be opened or toggled through XFCE Panel's remote plugin event. Bind
one of these commands in **Settings > Keyboard > Application Shortcuts**:

    xfce4-panel --plugin-event=xfce4controlcenter:open
    xfce4-panel --plugin-event=xfce4controlcenter:toggle

The command targets Control Center instances by plugin name, so it works without
knowing the panel plugin's numeric ID.

Runtime (optional): network-manager, bluez, xfce4-notifyd or dunst, redshift or gammastep,
`pactl` (volume slider), `pavucontrol` or `xfce4-mixer` (mixer shortcut), and XFCE Power
Manager (brightness slider and settings shortcut).

## Layout
    plugin/    XFCE panel plugin, panel button, popup placement
    ui/        popup window + toggle tiles (CSS uses theme colours -> light/dark)
    services/  one file per toggle + registry.c (add a Quick Setting = 1 file + 1 line)
    core/      CcService interface + CcManager (lifetime, lazy start)
    tests/     `make preview` (UI with fake services), services-test.c (headless)

## Design notes
- Panel battery, Wi-Fi, and Bluetooth indicators subscribe to system D-Bus when the
  applet loads. Quick Setting services still initialize lazily on the first click;
  there is no polling, and async calls are cancelled on unload.
- A tile shows the system's state: it updates from PropertiesChanged / xfconf signals,
  not from the click. Unsupported tiles are disabled with the reason as tooltip.
- Wi-Fi and Bluetooth tiles show the connected network or device; Bluetooth shows a
  device count when more than one device is connected.
- The panel button combines system-theme Wi-Fi, Bluetooth, sound, and battery icons;
  Wi-Fi uses the active access point's signal strength, battery uses UPower charge
  level/state, and hovering an icon shows its current status. Indicators are hidden
  when their status cannot be read; a system-settings icon is shown if all are
  unavailable.
- Brightness uses XFCE Power Manager's authorized backlight helper; volume uses the
  PulseAudio-compatible `pactl` command. Sliders are disabled with a tooltip when
  their required system support is unavailable.
- The media controls discover active MPRIS players on the session bus and show track
  metadata, artwork, and elapsed/total time when provided by the player.
- Night Light: gammastep/redshift have no state query, so state is kept in
  $XDG_RUNTIME_DIR (external changes are not noticed). X11 only.
- DND on xfce4-notifyd uses one synchronous xfconf set (xfconf has no async API).
