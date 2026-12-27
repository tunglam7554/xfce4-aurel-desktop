#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

echo "Building .deb package..."
dpkg-buildpackage -us -uc -b

mkdir -p release
mv -f ../*.deb release/ 2>/dev/null || true

echo "Done! Generated .deb package(s) in release/:"
ls -lh release/*.deb 2>/dev/null || true
