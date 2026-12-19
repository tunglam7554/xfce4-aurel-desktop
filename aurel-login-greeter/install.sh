#!/usr/bin/env bash
# install.sh - build and install the LightDM greeter (Debian / Ubuntu).
#
#   sudo ./install.sh                 install deps, build, install, activate
#   sudo ./install.sh --no-activate   install but do not switch LightDM to this greeter
#   sudo ./install.sh --no-deps       skip apt (deps already installed)
#   sudo ./install.sh --sync-theme    copy GTK theme / icons / cursor / font from your XFCE
#                                     desktop into the greeter (themes in ~ are copied to /usr/share)
#   sudo ./install.sh --uninstall     remove everything this script installed
#   options: -y (no questions), --prefix DIR (default /usr)
set -euo pipefail

BIN=aurel-login-greeter
PREFIX=/usr
SYSCONFDIR=/etc
ASSUME_YES=0
DO_DEPS=1
ACTIVATE=1
UNINSTALL=0
SYNC_THEME=0

DEPS=(build-essential pkg-config lightdm libgtk-3-dev liblightdm-gobject-dev libpulse-dev adwaita-icon-theme)

log()  { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33mwarning:\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        -y|--yes)      ASSUME_YES=1 ;;
        --no-deps)     DO_DEPS=0 ;;
        --no-activate) ACTIVATE=0 ;;
        --uninstall)   UNINSTALL=1 ;;
        --sync-theme)  SYNC_THEME=1 ;;
        --prefix)      shift; [ $# -gt 0 ] || die "--prefix needs a value"; PREFIX=$1 ;;
        -h|--help)     sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)             die "unknown option: $1 (try --help)" ;;
    esac
    shift
done

cd "$(dirname "$(readlink -f "$0")")"
[ -f Makefile ] && [ -d src ] || die "run this script from the project folder (Makefile / src missing)"

# ---------- root ----------
if [ "$(id -u)" -ne 0 ]; then
    command -v sudo >/dev/null || die "run as root (sudo not found)"
    log "re-running with sudo"
    exec sudo -E "$0" "$@"
fi

confirm() {
    [ "$ASSUME_YES" -eq 1 ] && return 0
    read -r -p "$1 [y/N] " ans
    case "$ans" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac
}

CONF_DIR="$SYSCONFDIR/aurel-login-greeter"
CONF="$CONF_DIR/greeter.conf"
DROPIN="$SYSCONFDIR/lightdm/lightdm.conf.d/50-$BIN.conf"

# ---------- uninstall ----------
if [ "$UNINSTALL" -eq 1 ]; then
    log "uninstalling"
    make uninstall PREFIX="$PREFIX" SYSCONFDIR="$SYSCONFDIR"
    log "done. LightDM falls back to its previous greeter at next start."
    exit 0
fi

# ---------- sync theme from the desktop user ----------
set_conf_key() {   # set_conf_key key value  (edits $CONF in place, no regex escaping issues)
    local tmp; tmp=$(mktemp)
    K=$1 V=$2 awk 'BEGIN{k=ENVIRON["K"]; v=ENVIRON["V"]; done=0}
        { if (!done && index($0, k "=") == 1) { print k "=" v; done=1 } else print }
        END{ if (!done) print k "=" v }' "$CONF" > "$tmp"
    cat "$tmp" > "$CONF"; rm -f "$tmp"
}

read_desktop_setting() {   # read_desktop_setting xfconf-name gtk-ini-key
    local val="" xml="$USER_HOME/.config/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml"
    if [ -r "$xml" ]; then
        val=$(sed -n "s/.*name=\"$1\" type=\"string\" value=\"\([^\"]*\)\".*/\1/p" "$xml" | head -n1)
    fi
    if [ -z "$val" ] && [ -r "$USER_HOME/.config/gtk-3.0/settings.ini" ]; then
        val=$(sed -n "s/^$2[[:space:]]*=[[:space:]]*//p" "$USER_HOME/.config/gtk-3.0/settings.ini" | head -n1)
    fi
    printf '%s' "$val"
}

copy_to_system() {   # copy_to_system themes|icons name
    local sub=$1 name=$2 src=""
    [ -n "$name" ] || return 0
    [ -d "/usr/share/$sub/$name" ] && return 0
    for d in "$USER_HOME/.$sub" "$USER_HOME/.local/share/$sub"; do
        [ -d "$d/$name" ] && { src="$d/$name"; break; }
    done
    if [ -z "$src" ]; then
        warn "$sub '$name' not found in /usr/share or in $USER_HOME; the greeter will fall back to the default"
        return 0
    fi
    log "copying $src -> /usr/share/$sub/ (the greeter cannot read your home folder)"
    cp -r "$src" "/usr/share/$sub/"
    if [ "$sub" = icons ] && [ -f "/usr/share/icons/$name/index.theme" ] && command -v gtk-update-icon-cache >/dev/null; then
        gtk-update-icon-cache -f -q "/usr/share/icons/$name" 2>/dev/null || true
    fi
}

if [ "$SYNC_THEME" -eq 1 ]; then
    TARGET_USER=${SUDO_USER:-}
    [ -n "$TARGET_USER" ] && [ "$TARGET_USER" != root ] || die "run with sudo from your normal user account (needs to know whose desktop to copy)"
    USER_HOME=$(getent passwd "$TARGET_USER" | cut -d: -f6)
    [ -f "$CONF" ] || die "$CONF not found; run ./install.sh first"

    THEME=$(read_desktop_setting ThemeName gtk-theme-name)
    ICONS=$(read_desktop_setting IconThemeName gtk-icon-theme-name)
    CURSOR=$(read_desktop_setting CursorThemeName gtk-cursor-theme-name)
    FONT=$(read_desktop_setting FontName gtk-font-name)
    log "desktop of $TARGET_USER: theme='$THEME' icons='$ICONS' cursor='$CURSOR' font='$FONT'"

    copy_to_system themes "$THEME"
    copy_to_system icons  "$ICONS"
    copy_to_system icons  "$CURSOR"

    [ -n "$THEME" ]  && set_conf_key theme "$THEME"
    [ -n "$ICONS" ]  && set_conf_key icon_theme "$ICONS"
    [ -n "$CURSOR" ] && set_conf_key cursor_theme "$CURSOR"
    [ -n "$FONT" ]   && set_conf_key font "$FONT"
    log "updated $CONF"
    exit 0
fi

# ---------- dependencies ----------
if [ "$DO_DEPS" -eq 1 ]; then
    command -v apt-get >/dev/null || die "apt-get not found; install deps manually and use --no-deps: ${DEPS[*]}"
    log "installing dependencies: ${DEPS[*]}"
    DEBIAN_FRONTEND=noninteractive apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install -y "${DEPS[@]}"
fi

# ---------- build ----------
log "building"
make clean >/dev/null
make -j"$(nproc)" PREFIX="$PREFIX" SYSCONFDIR="$SYSCONFDIR"

# ---------- install (keep the user's existing config) ----------
SAVED_CONF=""
if [ -f "$CONF" ]; then
    SAVED_CONF=$(mktemp)
    cp -p "$CONF" "$SAVED_CONF"
fi

log "installing to $PREFIX"
make install PREFIX="$PREFIX" SYSCONFDIR="$SYSCONFDIR"

if [ -n "$SAVED_CONF" ]; then
    if [ -f "$CONF" ]; then cp -p "$CONF" "$CONF.dist"; fi
    cp -p "$SAVED_CONF" "$CONF"
    rm -f "$SAVED_CONF"
    log "kept your existing settings in $CONF (new defaults saved as $CONF.dist)"
fi

# ---------- activation ----------
if [ "$ACTIVATE" -eq 0 ]; then
    rm -f "$DROPIN"
    log "installed, NOT activated. To activate later:"
    printf '    printf "[Seat:*]\\ngreeter-session=%s\\n" | sudo tee %s\n' "$BIN" "$DROPIN"
else
    if ! confirm "Make LightDM use this greeter from the next login screen?"; then
        rm -f "$DROPIN"
        log "not activated (re-run without --no-activate, or answer y)"
    else
        log "activated via $DROPIN"
        command -v lightdm >/dev/null || warn "lightdm is not installed"
        if [ -r /etc/X11/default-display-manager ] && ! grep -q lightdm /etc/X11/default-display-manager; then
            warn "default display manager is $(cat /etc/X11/default-display-manager), not lightdm"
        fi
    fi
fi

cat <<MSG

Done.
  Preview in your desktop : $BIN --preview    (password: demo)
  Test safely              : lightdm --test-mode --debug   (needs Xephyr)
  Config                   : $CONF
  Roll back                : sudo rm $DROPIN
  Uninstall                : sudo ./install.sh --uninstall
Keep a spare TTY (Ctrl+Alt+F3) the first time you reboot into it.
MSG
