# XFCE4 Calendar Applet

A **100% native** XFCE4 Panel 2.0 calendar, clock, and agenda plugin (`libcalendar-applet.so`) written in C against GTK3 and `libxfce4panel-2.0`. It registers in **Panel Preferences → Items → Add New Items** without touching your existing Clock plugin and opens a native panel-anchored popup (`xfce_panel_plugin_popup_window`) with no background daemon or Python runtime required.

## Features

- **Native Panel Button & Anchored Popup**: Uses `xfce_panel_create_toggle_button()` and `xfce_panel_plugin_popup_window()`—anchored right next to the panel button, blocking panel autohide while open, dismissing on `Escape` or outside click, and inheriting your XFCE GTK3 theme colors.
- **Custom Interactive Month Grid**: Highlights today and the selected date, shows optional ISO week numbers, supports Monday/Sunday week start, renders color-coded event dots under dates, and includes an inline Month/Year quick-jump view.
- **Vietnamese Lunar Date**: Shows the selected calendar date in the Vietnamese lunar calendar below the month grid, including leap months.
- **Day Agenda & Reminders**: Add timed or all-day events with color tags (`~/.local/share/xfce4-calendar-applet/events.tsv`), check off completed tasks, view upcoming events for the next 7 days, and receive desktop notifications (`notify-send`) for timed reminders.
- **Do Not Disturb**: Toggle XFCE desktop notifications from the popup header; the panel tray shows a badge with the total number of notifications in the list, including read ones (invisible when empty, its space stays reserved). Open applet settings in a separate window from the panel's **Configure** menu.
- **Live Settings**: Toggle 24h/12h clock, popup/panel seconds, ISO week numbers, panel calendar icon, Monday/Sunday week start, and panel format presets (`~/.config/xfce4-calendar-applet/settings.ini`).

## Installation

```bash
./install.sh
```

Then add it to any panel:
1. Right-click your XFCE4 panel → **Panel** → **Panel Preferences…** → **Items**.
2. Click **+ Add**, choose **Calendar Applet**, and click **Add**.

## Uninstall

```bash
./install.sh --uninstall
```
