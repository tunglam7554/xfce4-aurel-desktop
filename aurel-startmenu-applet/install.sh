#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"

usage() {
    cat <<EOF
Usage: $0 [--uninstall]

Options:
  (default)     Build and install the XFCE4 Start Menu panel plugin
  --uninstall   Remove files installed by Meson
EOF
}

require_commands() {
    local missing=0
    for cmd in "$@"; do
        if ! command -v "$cmd" >/dev/null 2>&1; then
            echo "Error: '$cmd' is required but not found." >&2
            missing=1
        fi
    done
    if [[ "$missing" -ne 0 ]]; then
        exit 1
    fi
}

run_privileged() {
    if [[ "$(id -u)" -eq 0 ]]; then
        "$@"
    elif [[ -n "${SUDO_ASKPASS:-}" ]]; then
        sudo -A -- "$@"
    elif [[ -t 0 || -t 2 ]]; then
        sudo -- "$@"
    else
        echo "Error: administrator access needs a terminal or SUDO_ASKPASS." >&2
        return 1
    fi
}

restart_panel() {
    if [[ -n "${DISPLAY:-}" ]] && command -v xfce4-panel >/dev/null 2>&1; then
        xfce4-panel -r >/dev/null 2>&1 || true
    fi
}

update_icon_cache() {
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        run_privileged gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
    fi
}

install_plugin() {
    require_commands meson ninja pkg-config cc

    if [[ -f "$BUILD_DIR/meson-private/coredata.dat" ]]; then
        meson setup --reconfigure --prefix=/usr "$BUILD_DIR" "$SCRIPT_DIR"
    else
        meson setup --prefix=/usr "$BUILD_DIR" "$SCRIPT_DIR"
    fi

    ninja -C "$BUILD_DIR"
    echo "Installing Start Menu plugin (may prompt for administrator access)..."
    run_privileged ninja -C "$BUILD_DIR" install
    update_icon_cache
    restart_panel

    cat <<EOF

Done! The XFCE4 Start Menu plugin has been installed.
Add it to a panel via Panel Preferences -> Items -> Add New Items -> Start Menu.
EOF
}

uninstall_plugin() {
    require_commands ninja
    if [[ ! -f "$BUILD_DIR/meson-private/coredata.dat" ]]; then
        echo "Error: no configured Meson build found at $BUILD_DIR." >&2
        echo "Run this script without arguments first, or uninstall from the configured build directory." >&2
        exit 1
    fi

    echo "Removing Start Menu plugin files (may prompt for administrator access)..."
    run_privileged ninja -C "$BUILD_DIR" uninstall
    update_icon_cache
    restart_panel
    echo "Uninstalled the XFCE4 Start Menu plugin. User settings and favorites were left untouched."
}

case "${1:-}" in
    "")
        install_plugin
        ;;
    --uninstall)
        uninstall_plugin
        ;;
    -h|--help)
        usage
        ;;
    *)
        usage >&2
        exit 1
        ;;
esac
