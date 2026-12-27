#!/bin/sh
# Run with sudo.
set -e
cd "$(dirname "$0")"
install -d -m 1777 /var/lib/aurel-wallpapers
install -m 755 aurel-wallpaper-sync /usr/local/bin/aurel-wallpaper-sync
install -m 644 aurel-wallpaper-sync.desktop /etc/xdg/autostart/aurel-wallpaper-sync.desktop
echo "Done. Log out and back in to start the sync."
