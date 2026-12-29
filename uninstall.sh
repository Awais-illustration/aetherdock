#!/usr/bin/env bash
set -euo pipefail

PREFIX_DATA="${XDG_DATA_HOME:-$HOME/.local/share}/aetherdock"
BIN_PATH="$HOME/.local/bin/aetherdock"
DESKTOP_PATH="${XDG_DATA_HOME:-$HOME/.local/share}/applications/aetherdock.desktop"
ICON_PATH="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps/aetherdock.png"
AUTOSTART_PATH="$HOME/.config/autostart/aetherdock.desktop"

rm -f "$BIN_PATH" "$DESKTOP_PATH" "$ICON_PATH" "$AUTOSTART_PATH"
rm -rf "$PREFIX_DATA/app"

if [ "${1:-}" = "--purge" ]; then
    rm -rf "$PREFIX_DATA"
    echo "Removed AetherDock and all user settings/pinned icons."
else
    echo "Removed AetherDock (kept user config in $PREFIX_DATA; pass --purge to remove it)."
fi

command -v update-desktop-database >/dev/null && update-desktop-database "${XDG_DATA_HOME:-$HOME/.local/share}/applications" 2>/dev/null || true
