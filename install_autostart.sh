#!/usr/bin/env bash
set -euo pipefail

DOCK_DIR="$(cd "$(dirname "$0")" && pwd)"
AUTOSTART_DIR="$HOME/.config/autostart"
DESKTOP_FILE="$AUTOSTART_DIR/liquid-glass-dock.desktop"

if [ "${1:-}" = "--remove" ]; then
    rm -f "$DESKTOP_FILE"
    echo "Removed autostart entry: $DESKTOP_FILE"
    exit 0
fi

mkdir -p "$AUTOSTART_DIR"
cat > "$DESKTOP_FILE" <<EOF
[Desktop Entry]
Type=Application
Name=Liquid Glass Dock
Comment=Custom iOS-inspired Liquid Glass Dock for Linux Mint
Exec=$DOCK_DIR/run.sh
Hidden=false
NoDisplay=false
X-GNOME-Autostart-enabled=true
X-GNOME-Autostart-Delay=2
EOF

echo "Enabled autostart on login: $DESKTOP_FILE"
echo "Run '$0 --remove' anytime to disable it."
