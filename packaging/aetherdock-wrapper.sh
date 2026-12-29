#!/usr/bin/env bash
set -euo pipefail

# Per-user data directory so pinned icons & settings survive upgrades cleanly
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/aetherdock"
BIN_DIR=""

if [ -x "/usr/lib/aetherdock/aetherdock" ]; then
    BIN_DIR="/usr/lib/aetherdock"
elif [ -x "$HOME/.local/share/aetherdock/app/aetherdock" ]; then
    BIN_DIR="$HOME/.local/share/aetherdock/app"
else
    SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
    BIN_DIR="$SCRIPT_DIR"
fi

mkdir -p "$DATA_DIR/assets/icons"
cp -f "$BIN_DIR/prepare_assets.py" "$DATA_DIR/prepare_assets.py"
cd "$DATA_DIR"

if [ ! -f "$DATA_DIR/assets/pinned.conf" ] || \
   [ ! -f "$DATA_DIR/assets/apps.db" ] || \
   [ ! -f "$DATA_DIR/assets/font.png" ] || \
   [ ! -f "$DATA_DIR/assets/wallpaper.png" ]; then
    python3 "$DATA_DIR/prepare_assets.py"
fi

exec "$BIN_DIR/aetherdock" "$@"
