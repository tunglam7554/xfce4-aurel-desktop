# Upstream code notices

Aurel Screenshot includes the following X11 capture modules from
[xfce4-screenshooter](https://gitlab.xfce.org/apps/xfce4-screenshooter),
retrieved from commit `1fc0994910ca1d2c97cd55d77b619017d7184362`:

- `src/capture/xfce/screenshooter-capture-x11.c` and `.h`
- `src/capture/xfce/screenshooter-select-x11.c` and `.h`
- `src/capture/xfce/screenshooter-utils-x11.c` and `.h`

Local change (2026-12-27): in `screenshooter-capture-x11.c`, the blocking
`sleep()` before a delayed region capture is replaced by Aurel's on-screen
countdown. The other files are unmodified.

Their original copyright and license notices are preserved in each file.
These source files are licensed under GNU GPL version 2 or (at your option)
any later version. The full license text is in `COPYING`. The compatibility
headers and adapters in `src/capture/xfce/` and `src/capture/` are Aurel code;
the imported modules remain clearly separated for future updates and review.

The extraction currently retains `libxfce4ui` for XFCE's frame-extents and
screen-geometry helpers used by the upstream implementation. The build does
not include the Screenshooter application, dialogs, panel plugin, preferences,
uploaders, or actions.
