#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

if [ ! -f assets/pinned.conf ] || [ ! -f assets/apps.db ] || [ ! -f assets/font.png ] || [ ! -f assets/wallpaper.png ]; then
    python3 prepare_assets.py
fi

if [ ! -x ./aetherdock ]; then
    make
fi

exec ./aetherdock "$@"
