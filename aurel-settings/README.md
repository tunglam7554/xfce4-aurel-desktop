# Aurel Settings

A lightweight settings application for XFCE, built with Rust and GTK3. The Appearance page discovers installed GTK3 and icon themes, applies them through XFCE Xfconf, and supports the GTK3 light/dark preference. Pages without integration are explicitly presented as being prepared for XFCE integration.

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
