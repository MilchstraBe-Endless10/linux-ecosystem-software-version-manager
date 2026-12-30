#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${1:-/tmp/cosmos-broker-build}"

cmake -S "$ROOT/src/qtquick" -B "$BUILD" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DCOSMOS_INSTALL_SYSTEM_UPDATE_BROKER=ON
env -u MAKEFLAGS cmake --build "$BUILD" \
    --target cosmos_software_version_manager pacman_update_worker pacman_update_broker \
    --parallel 1
sudo cmake --install "$BUILD"
sudo dbus-send --system --type=signal / org.freedesktop.DBus.ReloadConfig
echo "Installed. Run: cosmos_software_version_manager"
