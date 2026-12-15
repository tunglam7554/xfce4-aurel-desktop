#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"

APP_DATA_DIR="$DATA_HOME/xfce4-calendar-applet"
ICON_THEME_DIR="$DATA_HOME/icons/hicolor"
BIN_DIR="$HOME/.local/bin"
AUTOSTART_DIR="$CONFIG_HOME/autostart"
PANEL_DIR="$CONFIG_HOME/xfce4/panel"
META_FILE="$APP_DATA_DIR/install-meta.json"

PLUGIN_DESKTOP_DIR="/usr/share/xfce4/panel/plugins"
if [[ -d /usr/lib/x86_64-linux-gnu/xfce4/panel/plugins ]]; then
    PLUGIN_LIB_DIR="/usr/lib/x86_64-linux-gnu/xfce4/panel/plugins"
elif [[ -d /usr/lib/aarch64-linux-gnu/xfce4/panel/plugins ]]; then
    PLUGIN_LIB_DIR="/usr/lib/aarch64-linux-gnu/xfce4/panel/plugins"
else
    PLUGIN_LIB_DIR="/usr/lib/xfce4/panel/plugins"
fi

usage() {
    cat <<EOF
Usage: $0 [--uninstall]

Options:
  (default)     Build and install the native XFCE4 Calendar Applet panel plugin
  --uninstall   Remove the panel plugin and installed files
EOF
}

run_privileged() {
    if [[ "$(id -u)" -eq 0 ]]; then
        "$@"
    else
        sudo "$@"
    fi
}

require_deps() {
    local missing=0
    for cmd in gcc xfce4-panel; do
        if ! command -v "$cmd" >/dev/null 2>&1; then
            echo "Error: '$cmd' is required but not found." >&2
            missing=1
        fi
    done
    if [[ "$missing" -ne 0 ]]; then
        exit 1
    fi
}

install_panel_plugin() {
    # Clean up any legacy daemon autostart/CLI from earlier versions
    if [[ -x "$BIN_DIR/xfce4-calendar-applet" ]]; then
        "$BIN_DIR/xfce4-calendar-applet" --quit 2>/dev/null || true
    fi
    rm -f "$AUTOSTART_DIR/xfce4-calendar-applet.desktop"

    local tmp_so="/tmp/libcalendar-applet.$$.so"
    echo "Building native XFCE4 panel plugin (in-process GTK3 popup)..."
    gcc -shared -fPIC -O2 -Wall -Wextra -Werror \
        "$SCRIPT_DIR/plugin/calendar_plugin.c" \
        "$SCRIPT_DIR/plugin/panel_api.c" \
        "$SCRIPT_DIR/plugin/store.c" \
        -o "$tmp_so" -ldl -lm

    echo "Installing panel plugin into $PLUGIN_LIB_DIR and $PLUGIN_DESKTOP_DIR (may prompt for sudo)..."
    run_privileged install -d "$PLUGIN_LIB_DIR" "$PLUGIN_DESKTOP_DIR"
    run_privileged install -m 0644 "$tmp_so" "$PLUGIN_LIB_DIR/libcalendar-applet.so"
    run_privileged install -m 0644 "$SCRIPT_DIR/plugin/calendar-applet.desktop" "$PLUGIN_DESKTOP_DIR/calendar-applet.desktop"
    rm -f "$tmp_so"

    if [[ -n "${DISPLAY:-}" ]]; then
        xfce4-panel -r >/dev/null 2>&1 || true
    fi

    cat <<EOF

Done! Native "Calendar Applet" plugin installed (no background daemon needed).
Your default Clock plugin was left untouched.

To add it to a panel:
  1. Right-click your panel -> Panel -> Panel Preferences -> Items
  2. Click "+ Add", search for "Calendar Applet", and click "Add"
EOF
}

uninstall_all() {
    if [[ -x "$BIN_DIR/xfce4-calendar-applet" ]]; then
        "$BIN_DIR/xfce4-calendar-applet" --quit 2>/dev/null || true
    fi

    if [[ -f "$META_FILE" ]]; then
        local restored_id
        restored_id="$(python3 -c "import json,sys; print(json.load(open(sys.argv[1])).get('replaced_plugin_id',''))" "$META_FILE" 2>/dev/null || true)"
        if [[ -n "$restored_id" ]] && command -v xfconf-query >/dev/null 2>&1; then
            xfconf-query -c xfce4-panel -p "/plugins/plugin-$restored_id" -R -r 2>/dev/null || true
            xfconf-query -c xfce4-panel -p "/plugins/plugin-$restored_id" -n -t string -s "clock"
            rm -f "$PANEL_DIR/genmon-${restored_id}.rc"
        fi
    fi

    if [[ -f "$PLUGIN_LIB_DIR/libcalendar-applet.so" ]] || [[ -f "$PLUGIN_DESKTOP_DIR/calendar-applet.desktop" ]]; then
        echo "Removing panel plugin from $PLUGIN_LIB_DIR and $PLUGIN_DESKTOP_DIR (may prompt for sudo)..."
        run_privileged rm -f "$PLUGIN_LIB_DIR/libcalendar-applet.so" "$PLUGIN_DESKTOP_DIR/calendar-applet.desktop"
    fi

    rm -f "$AUTOSTART_DIR/xfce4-calendar-applet.desktop"
    rm -f "$BIN_DIR/xfce4-calendar-applet"
    rm -f "$ICON_THEME_DIR/scalable/status/calendar-applet-notifications-empty-symbolic.svg" \
        "$ICON_THEME_DIR/scalable/status/calendar-applet-notifications-filled-symbolic.svg"
    if [[ -f "$ICON_THEME_DIR/index.theme" ]] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache --force "$ICON_THEME_DIR" >/dev/null ||
            echo "Warning: unable to update the user icon cache after uninstall." >&2
    fi
    rm -rf "$APP_DATA_DIR/xfce4_calendar_applet" "$META_FILE" "$APP_DATA_DIR/panel-backup.txt" "$APP_DATA_DIR/panel_cache.txt"

    if [[ -n "${DISPLAY:-}" ]]; then
        xfce4-panel -r >/dev/null 2>&1 || true
    fi

    echo "Uninstalled xfce4-calendar-applet. (Your saved events remain in $APP_DATA_DIR if present.)"
}

case "${1:-}" in
    "")
        require_deps
        install_panel_plugin
        ;;
    --uninstall)
        uninstall_all
        ;;
    -h|--help)
        usage
        ;;
    *)
        usage >&2
        exit 1
        ;;
esac
