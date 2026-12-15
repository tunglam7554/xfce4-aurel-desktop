# Architecture

The plugin is a single shared module (`libstartmenu.so`) loaded by `xfce4-panel`. Each concern lives in its own file with a small header.

| File | Responsibility |
|---|---|
| `src/plugin.c` | Panel integration: toggle button, icon sizing, autohide blocking, settings, IPC wiring |
| `src/menu.c` | GTK UI: header, scrollable tab bar, List/Grid views, search, footer, keyboard, positioning |
| `src/settings.c` | Configuration dialog (`XfceTitledDialog`) and `XfceRc` settings persistence |
| `src/ipc.c` | Session D-Bus service (`org.xfce.StartMenuPlugin`) for remote popup control |
| `src/cli.c` | Standalone `xfce-start-menu` CLI client using `GDBus` |
| `src/app-model.c` | Application discovery (GIO), categories, de-duplication, search scoring |
| `src/storage.c` | Favorites + recent history (GKeyFile) |
| `src/session.c` | Log out / shut down via xfce4-session D-Bus, CLI fallback |

## Key decisions

- **Discovery:** `g_app_info_get_all()` + `g_app_info_should_show()` honors `NoDisplay`, `Hidden` and `OnlyShowIn`. Only `GDesktopAppInfo` entries are kept.
- **Categories:** derived from each entry's `Categories=` key and mapped to friendly labels (Development, Games, Internet, Multimedia, Accessories, ...). Only categories that contain apps get a tab; unmatched apps go to "Other". Anything with `Settings`/`DesktopSettings`/`HardwareSettings` is flagged and excluded from All Applications and category tabs (it still appears in search).
- **De-duplication:** same display name and same command line.
- **Live updates:** `GAppInfoMonitor` triggers a debounced (750 ms) reload when apps are installed or removed.
- **Fast startup:** the app list is loaded in an idle callback, not in `construct()`.
- **Persistence:** `~/.config/xfce4/panel/startmenu-state.ini` (`favorites`, `recent`, max 15). Missing or corrupt file means empty state; uninstalled apps are skipped silently. No root needed.
- **Positioning:** `xfce_panel_plugin_position_widget()` places the window above, below or beside the panel (top, bottom, left, right) and keeps it on the current monitor.
- **Close behaviour:** the window closes on `notify::is-active` (click outside), Escape, or after launching. A 250 ms guard stops the panel button from instantly re-opening the menu when it is clicked to close it.
- **Popup & Sizing:** External margins and CSS box-shadows are omitted so the popup aligns flush with the XFCE panel while preserving rounded corners under a compositor. Effective popup dimensions are clamped to the active monitor's workarea.
- **Settings:** Stored via `XfceRc` (`xfce_panel_plugin_save_location`) in `~/.config/xfce4/panel/startmenu-<id>.rc` and applied dynamically.
- **IPC & CLI:** The plugin owns `org.xfce.StartMenuPlugin` on the session D-Bus (`/org/xfce/StartMenuPlugin`), exposing `Open`, `Close`, and `Toggle` methods. `xfce-start-menu` calls these methods over `GDBus` without linking GTK.
- **Session actions:** a confirmation dialog first, then `org.xfce.SessionManager` `Logout`/`Shutdown`; if D-Bus fails, `xfce4-session-logout --logout|--halt`. Errors are shown in a dialog; buttons are disabled if no session manager is found.
- **Launching:** `g_app_info_launch()` with a `GdkAppLaunchContext` (startup notification, correct timestamp).

## Keyboard

Type anywhere to search · Enter launches the best match · Down/Up moves between search and list/grid · Enter on an item launches it · Esc closes.

## Not implemented yet (good next steps)

Drag-to-reorder favorites, AccountsService D-Bus avatar lookup (currently `~/.face`, `~/.face.icon`, `/var/lib/AccountsService/icons/$USER`), context menu (desktop actions), suspend/restart buttons.
