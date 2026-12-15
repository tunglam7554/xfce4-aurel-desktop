#!/usr/bin/env bash

set -euo pipefail

PROJECT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$PROJECT_DIR/build"

cd "$PROJECT_DIR"

for command in meson ninja sudo; do
  if ! command -v "$command" >/dev/null 2>&1; then
    echo "Error: required command '$command' was not found." >&2
    exit 1
  fi
done

if [[ -f "$BUILD_DIR/build.ninja" ]]; then
  meson setup --reconfigure "$BUILD_DIR" --prefix=/usr
else
  meson setup "$BUILD_DIR" --prefix=/usr
fi

ninja -C "$BUILD_DIR"
if [[ -t 0 ]]; then
  sudo ninja -C "$BUILD_DIR" install
else
  if [[ -z "${SUDO_ASKPASS:-}" ]]; then
    for helper in /usr/bin/ssh-askpass /usr/lib/ssh/x11-ssh-askpass /usr/bin/ksshaskpass; do
      if [[ -x "$helper" ]]; then
        export SUDO_ASKPASS="$helper"
        break
      fi
    done
  fi

  if [[ -n "${SUDO_ASKPASS:-}" && -x "$SUDO_ASKPASS" ]]; then
    sudo -A ninja -C "$BUILD_DIR" install
  else
    echo "Error: no terminal or askpass helper is available for sudo." >&2
    echo "Run this script from a terminal, or set SUDO_ASKPASS to an executable askpass helper." >&2
    exit 1
  fi
fi

if command -v xfce4-panel >/dev/null 2>&1; then
  xfce4-panel -r
fi

echo "Workspace Overview installed."
