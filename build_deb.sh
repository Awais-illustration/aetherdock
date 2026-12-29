#!/usr/bin/env bash
set -euo pipefail

SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
VERSION="1.0.0"
ARCH="$(dpkg --print-architecture)"
PKG_NAME="aetherdock_${VERSION}_${ARCH}"
STAGE_DIR="$SRC_DIR/dist/$PKG_NAME"
OUT_DEB="$SRC_DIR/dist/${PKG_NAME}.deb"

echo "Building AetherDock binary and app icon..."
make -C "$SRC_DIR"
python3 "$SRC_DIR/make_app_icon.py"

rm -rf "$STAGE_DIR" "$OUT_DEB"
mkdir -p \
    "$STAGE_DIR/DEBIAN" \
    "$STAGE_DIR/usr/bin" \
    "$STAGE_DIR/usr/lib/aetherdock" \
    "$STAGE_DIR/usr/share/applications" \
    "$STAGE_DIR/usr/share/icons/hicolor/256x256/apps"

install -m 755 "$SRC_DIR/aetherdock" "$STAGE_DIR/usr/lib/aetherdock/aetherdock"
install -m 755 "$SRC_DIR/prepare_assets.py" "$STAGE_DIR/usr/lib/aetherdock/prepare_assets.py"
install -m 755 "$SRC_DIR/packaging/aetherdock-wrapper.sh" "$STAGE_DIR/usr/bin/aetherdock"
install -m 644 "$SRC_DIR/packaging/aetherdock.desktop" "$STAGE_DIR/usr/share/applications/aetherdock.desktop"
install -m 644 "$SRC_DIR/packaging/aetherdock.png" "$STAGE_DIR/usr/share/icons/hicolor/256x256/apps/aetherdock.png"

cat > "$STAGE_DIR/DEBIAN/control" <<EOF
Package: aetherdock
Version: ${VERSION}
Section: x11
Priority: optional
Architecture: ${ARCH}
Depends: libc6, libx11-6, libxfixes3, libxext6, libegl1, libgles2, libpng16-16t64 | libpng16-16, python3, python3-pil
Maintainer: Awais Ali <https://github.com/Awais-illustration>
Description: iOS-inspired liquid glass dock for Linux (X11)
 AetherDock is a lightweight, GPU-accelerated OpenGL ES desktop dock featuring
 optical wallpaper refraction, flowing liquid caustic ribbons, oxygen-bubble
 hover particles, squash-and-stretch spring physics, drag-to-pin XDND support,
 live system icon-theme syncing, and Light / Dark / Aurora glass modes.
EOF

cat > "$STAGE_DIR/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
command -v update-desktop-database >/dev/null && update-desktop-database /usr/share/applications 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
exit 0
EOF

chmod 755 "$STAGE_DIR/DEBIAN" "$STAGE_DIR/DEBIAN/postinst"
dpkg-deb --build --root-owner-group "$STAGE_DIR" "$OUT_DEB"
echo ""
echo "Built package: $OUT_DEB"
echo "Install with:  sudo apt install \"$OUT_DEB\""
