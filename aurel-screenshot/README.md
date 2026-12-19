# Aurel Screenshot

A GTK3 screenshot utility for XFCE. Launching `aurel-screenshot` opens the
floating Capture Overlay directly; there is no main capture window.

## Current scope

- X11 full-screen capture, active-window capture, and rectangle selection.
- Optional cursor capture and active-window decorations.
- Capture delays of None, 3, 5, and 10 seconds, with the last mode and delay
  remembered in `~/.config/aurel-screenshot/settings.ini`.
- The original capture is copied to the clipboard and opened in a basic
  Screenshot Editor window with Save and Copy actions.
- A GLib asynchronous backend interface intended to support a future
  XDG Desktop Portal implementation.

The overlay opens at the top center of the screen with Rectangle, Window, and
Full Screen choices visible in its bar. The last used mode is selected
automatically. Select a mode, then press **Capture**. Window mode currently
captures the active window; click-to-select window picking is still to be
added. Wayland portal support, annotation, crop, undo/redo, and sharing are not
implemented yet.

## Build dependencies

On Debian or Ubuntu:

```sh
sudo apt install build-essential meson ninja-build pkg-config \
  libgtk-3-dev libxfce4ui-2-dev libx11-dev libxi-dev libxext-dev \
  libcairo2-dev
```

`libxfixes-dev` is optional; without it the upstream capture code uses its
fallback cursor path.

Build and run:

```sh
meson setup build
meson compile -C build
./build/aurel-screenshot
```

## Reuse and licensing

The X11 capture, region-selection and X11 utility files in
`src/capture/xfce/` come from xfce4-screenshooter. Their file headers are kept
intact, the imported commit and file list are in `UPSTREAM-NOTICES.md`, and the
GPL-2.0-or-later license text is in `COPYING`. Aurel's backend interface,
application shell and compatibility adapters are separate from the imported
files.

`libxfce4ui` remains a dependency for upstream's X11 frame-extents and screen
geometry helpers. The build does not include the upstream application UI,
preferences, panel plugin, uploaders or action system.
