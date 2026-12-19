# aurel-login-greeter

GNOME-style LightDM greeter for XFCE, native C / GTK3.

```
src/main.c        app, windows, overlay layout, CSS loading
src/auth.c        LightDM wrapper (+ --preview fake backend)
src/login_box.c   user picker, avatar, name, password entry, back button
src/top_menu.c    bottom-right menus: session, language, accessibility, power
src/status_bar.c  top-right strip: [clipboard slot] wifi bt volume battery clock
src/net_status.c  Wi-Fi / wired state + signal strength (NetworkManager, D-Bus)
src/bt_status.c   Bluetooth adapter / connected device (BlueZ, D-Bus)
src/vol_status.c  default sink volume + mute (libpulse; works with pipewire-pulse)
src/avatar.c      round avatar widget
data/             greeter.css, greeter.conf, .desktop, lightdm drop-in
```

## Build (Debian)

    sudo apt install build-essential pkg-config libgtk-3-dev liblightdm-gobject-1-dev libpulse-dev
    make

## Preview inside your current desktop (no LightDM needed)

    make run        # password: demo

## Install

Easiest: `sudo ./install.sh` (installs deps, builds, installs, asks before activating).
Options: `--no-activate`, `--no-deps`, `--uninstall`, `-y`, `--prefix DIR`.

Manual:

    sudo make install
    # takes effect at next LightDM start (or: sudo systemctl restart lightdm  -> ends your session)

Test the real thing safely first: `lightdm --test-mode --debug` (needs Xephyr).
Keep a spare TTY (Ctrl+Alt+F3) the first time.

## Roll back

    sudo rm /etc/lightdm/lightdm.conf.d/50-aurel-login-greeter.conf

## Match the desktop panel

Edit `[panel]` in `/etc/aurel-login-greeter/greeter.conf` so that `height`, `icon_size`,
`slot_width`, `right_padding` and `clock_format` equal your xfce4-panel. Compare
a login screenshot and a desktop screenshot at the same resolution and adjust until
the icons line up. Keep `reserve_clipboard_slot=true` if the desktop shows a clipboard
icon (it leaves an empty slot at login so the other icons stay in the same place).

## Status icons (live)

- Wi-Fi / wired: NetworkManager over the system bus (signal-driven, 15 s safety poll).
- Bluetooth: BlueZ over the system bus; icon disappears if there is no adapter.
- Volume: libpulse, default sink; muted / low / medium / high.
- Battery: sysfs, hidden on machines without a battery.

Unavailable service / hardware: `keep_unavailable_slots=true` leaves an empty slot so the other
icons stay aligned with the desktop panel; `false` collapses it.

Volume at the login screen: the greeter runs as user `lightdm`, which normally has no sound
server. Either it connects to one that is already running, or set `pulse_autospawn=true` so
libpulse starts a PulseAudio for `lightdm`. Note this is the greeter's server, not your user's
volume. Debug what each icon reports: `G_MESSAGES_DEBUG=all make run`.

## Theme, icons, font not applied?

The greeter runs as user `lightdm`: it ignores your `~/.config`, `~/.themes` and `~/.icons`.
It only uses `theme=`, `icon_theme=`, `font=`, `cursor_theme=` from
`/etc/aurel-login-greeter/greeter.conf`, and only themes installed in `/usr/share`.

    sudo ./install.sh --sync-theme     # copies your XFCE theme/icons/cursor/font settings,
                                       # and any theme living in your home folder, into the greeter

Check what it actually loaded (look for `config:`, `in use:` and warnings):

    aurel-login-greeter --preview 2>&1 | grep -E "config:|in use|not installed"
    sudo tail /var/log/lightdm/x-0-greeter.log      # real login screen

Note: re-running `install.sh` keeps your existing /etc config (new defaults go to greeter.conf.dist),
so edits made to data/greeter.conf in the source folder do not reach /etc by themselves.

## Mouse cursor

The greeter sets a default cursor on the X root window and every toplevel. If it is still
invisible: set `cursor_theme=` (e.g. Adwaita, DMZ-White) and `cursor_size=` in greeter.conf,
make sure that theme is installed system-wide, and check `xserver-command` in
/etc/lightdm/lightdm.conf is not `X -nocursor`.

## Wallpaper

`background=` in greeter.conf is drawn as-is (cover). Point it at a pre-blurred image;
the settings app can write this key later. The greeter runs as user `lightdm`, so the
image must be readable by it (e.g. under /usr/share/backgrounds or /var/lib/...).

## TODO (next phases)

- Live Wi-Fi (NetworkManager), Bluetooth (BlueZ), volume (PulseAudio) state in status_bar.c
- Confirmation dialog for restart / shut down
- Fingerprint / auth-method icons under the password field
- Caps Lock warning, manual "Other user…" login, guest session
- gettext, .deb packaging, config sync with the settings app
