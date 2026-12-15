# xfce4-bluetooth-applet

Native XFCE Panel plugin (C, GTK3, GDBus -> BlueZ). Status: Phases 1-3 done, connect/disconnect/pair calls in place,
BlueZ pairing agent (PIN / passkey / confirmation) is Phase 4 and not written yet.

## Dependencies (Debian)
    sudo apt install build-essential meson ninja-build pkg-config libglib2.0-dev-bin \
         libgtk-3-dev libxfce4panel-2.0-dev libxfce4util-dev bluez
    # optional, only for the settings button:  sudo apt install blueman

## Build & install
    meson setup build --prefix=/usr
    ninja -C build
    sudo ninja -C build install
    xfce4-panel -r                      # reload the panel
Then: right-click panel -> Panel -> Add New Items -> Bluetooth.

## Debug / logs
    xfce4-panel -q
    G_MESSAGES_DEBUG=xfce4-bluetooth-applet PANEL_DEBUG=1 xfce4-panel 2>&1 | grep -i bluetooth
    busctl --system tree org.bluez      # what BlueZ exposes
    rfkill list                         # "blocked" adapters cannot be powered on

## Layout
    src/core        constants (popup size, spacing, icon sizes), logging
    src/bluetooth   bt-client: object manager, adapter/device state, discovery ownership, pair/connect
    src/ui          bt-popup: fixed 360x480 window, header, scrollable list, footer
    src/plugin      bt-plugin: panel button, popup positioning/lifecycle
    data            style.css (theme colours only, light/dark follow GTK theme), .desktop
