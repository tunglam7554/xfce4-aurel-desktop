# Aurel Settings

A lightweight settings application for XFCE, built with Rust and GTK3. The Appearance page discovers installed GTK3 and icon themes, applies them through XFCE Xfconf, and supports the GTK3 light/dark preference. Pages without integration are explicitly presented as being prepared for XFCE integration.

## Advanced page

Advanced lists every installed XFCE settings tool found through its desktop entry, including ones that overlap with native Aurel pages, and opens each in its own window. To hide tools, add their executable names to `HIDDEN_COMMANDS` in `src/advanced/settings_metadata.rs`.

## Input Sources

The Keyboard page manages XKB layouts through XFCE's `keyboard-layout` Xfconf channel (X11 only, at most four layouts). It needs `xfconf-query`, `setxkbmap` (package `x11-xkb-utils`) and `xkb-data`. IBus and Fcitx 5 keep their own settings.

## Power page

Battery data comes from UPower, power modes from power-profiles-daemon, and suspend, power button and critical battery settings from XFCE Power Manager (`xfce4-power-manager` Xfconf channel). Sections that do not apply to the machine are hidden or disabled.

## Notifications page

Settings are stored in XFCE's `xfce4-notifyd` Xfconf channel; no daemon or history viewer is added. The controls are available only when xfce4-notifyd owns `org.freedesktop.Notifications`, and depend on its version (urgent control 0.7.0+, history exclusion 0.7.3+, centre positions 0.9+). xfce4-notifyd has no global popup switch, lock screen option or per-application sound setting, so none is shown.

## Build and run

On Debian, install the build dependencies and Rust/Cargo:

```sh
sudo apt install build-essential pkg-config libgtk-3-dev libxfconf-0-dev libwnck-3-dev rustc cargo
```

Then build or launch from the project directory:

```sh
cargo run
```

GTK3 theme and icon selections persist in XFCE's `xsettings` channel. The appearance mode is stored in the user's GTK3 `settings.ini`. This app is GTK3; GTK4 applications use separate theme and color-scheme mechanisms and are not changed by these controls.
