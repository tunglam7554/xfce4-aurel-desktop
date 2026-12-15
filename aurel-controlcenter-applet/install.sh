#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

make

if [[ "$EUID" -eq 0 ]]; then
  make install
else
  if ! command -v sudo >/dev/null 2>&1; then
    printf 'Error: sudo is required to install the applet system-wide.\n' >&2
    exit 1
  fi
  sudo make install
fi

xfce4-panel -r
printf 'Control Center installed and XFCE Panel restarted.\n'
