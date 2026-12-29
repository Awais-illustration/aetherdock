#!/usr/bin/env bash
set -euo pipefail

SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
PREFIX_DATA="${XDG_DATA_HOME:-$HOME/.local/share}/aetherdock"
APP_DIR="$PREFIX_DATA/app"
BIN_DIR="$HOME/.local/bin"
DESKTOP_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
ICON_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps"
ENABLE_AUTOSTART=0

if [ "${1:-}" = "--autostart" ]; then
    ENABLE_AUTOSTART=1
fi

echo "Building AetherDock..."
make -C "$SRC_DIR"

echo "Generating app icon..."
python3 "$SRC_DIR/make_app_icon.py"

echo "Installing files to $APP_DIR ..."
mkdir -p "$APP_DIR" "$BIN_DIR" "$DESKTOP_DIR" "$ICON_DIR" "$PREFIX_DATA/assets/icons"

install -m 755 "$SRC_DIR/aetherdock" "$APP_DIR/aetherdock"
install -m 755 "$SRC_DIR/prepare_assets.py" "$APP_DIR/prepare_assets.py"
install -m 755 "$SRC_DIR/packaging/aetherdock-wrapper.sh" "$BIN_DIR/aetherdock"
install -m 644 "$SRC_DIR/packaging/aetherdock.desktop" "$DESKTOP_DIR/aetherdock.desktop"
install -m 644 "$SRC_DIR/packaging/aetherdock.png" "$ICON_DIR/aetherdock.png"

if [ "$ENABLE_AUTOSTART" -eq 1 ]; then
    mkdir -p "$HOME/.config/autostart"
    cp "$SRC_DIR/packaging/aetherdock.desktop" "$HOME/.config/autostart/aetherdock.desktop"
    echo "Enabled autostart on login."
fi

command -v update-desktop-database >/dev/null && update-desktop-database "$DESKTOP_DIR" 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t -f "${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor" 2>/dev/null || true

echo ""
echo "AetherDock installed successfully!"
echo "  Launch from menu: Applications -> AetherDock"
echo "  Launch from terminal: aetherdock"
echo "  Note: Make sure $BIN_DIR is in your PATH."
