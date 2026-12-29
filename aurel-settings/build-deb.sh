#!/usr/bin/env bash
# Đóng gói Aurel Settings thành file .deb
set -euo pipefail
cd "$(dirname "$0")"

PKG=aurel-settings
VERSION=$(sed -n 's/^version *= *"\(.*\)"/\1/p' Cargo.toml | head -n1)
ARCH=$(dpkg --print-architecture)

cargo build --release

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
ROOT="$WORK/root"
chmod 755 "$WORK"

install -Dm755 "${CARGO_TARGET_DIR:-target}/release/$PKG" "$ROOT/usr/bin/$PKG"
strip "$ROOT/usr/bin/$PKG"
install -Dm644 data/com.aurel.Settings.desktop \
    "$ROOT/usr/share/applications/com.aurel.Settings.desktop"

# Tự dò các thư viện mà file chạy cần
mkdir -p "$WORK/debian"
touch "$WORK/debian/control"
LIBS=$(cd "$WORK" && dpkg-shlibdeps -O "root/usr/bin/$PKG" | sed -n 's/^shlibs:Depends=//p')

mkdir -p "$ROOT/DEBIAN"
cat > "$ROOT/DEBIAN/control" <<CONTROL
Package: $PKG
Version: $VERSION
Section: x11
Priority: optional
Architecture: $ARCH
Maintainer: Aurel <aurel@localhost>
Installed-Size: $(du -sk "$ROOT/usr" | cut -f1)
Depends: $LIBS, xfconf, x11-xkb-utils, xkb-data
Recommends: pkexec | policykit-1, locales, xfce4-notifyd
Description: Settings application for XFCE
 A native GTK3 settings app for the XFCE desktop.
CONTROL

mkdir -p dist
OUT="dist/${PKG}_${VERSION}_${ARCH}.deb"
dpkg-deb --root-owner-group --build "$ROOT" "$OUT"
echo "Xong: $OUT"
