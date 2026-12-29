#!/usr/bin/env python3
"""
Phase 2 asset & app database builder for Liquid Glass Dock.
- Exports current Cinnamon wallpaper -> assets/wallpaper.png
- Generates crisp TrueType ASCII font atlas -> assets/font.png
- Scans ALL installed .desktop apps -> assets/apps.db
- Maintains persistent pinned layout -> assets/pinned.conf
- Resolves icons on demand via: prepare_assets.py --icon <name_or_wmclass> <out.png>
"""
import configparser
import os
import re
import shutil
import subprocess
import sys
import urllib.parse
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

BASE_DIR = Path(__file__).resolve().parent
ASSETS_DIR = BASE_DIR / "assets"
ICONS_DIR = ASSETS_DIR / "icons"
PINNED_CONF = ASSETS_DIR / "pinned.conf"
APPS_DB = ASSETS_DIR / "apps.db"
FONT_PNG = ASSETS_DIR / "font.png"

# Universal default dock apps present across most Linux desktops.
# Each entry auto-detects the first installed binary on the user's distro.
DEFAULT_PINNED = [
    (
        "files",
        "Files",
        ["system-file-manager", "org.gnome.Nautilus", "nemo", "dolphin", "thunar"],
        ["nemo", "nautilus", "dolphin", "thunar", "pcmanfm", "xdg-open $HOME"],
        "files",
        0,
    ),
    (
        "browser",
        "Browser",
        ["firefox", "firefox-esr", "web-browser", "chromium", "google-chrome", "brave-browser"],
        ["firefox", "firefox-esr", "chromium", "google-chrome", "brave-browser", "xdg-open https://"],
        "firefox",
        0,
    ),
    (
        "terminal",
        "Terminal",
        ["utilities-terminal", "gnome-terminal", "org.gnome.Terminal", "konsole", "xfce4-terminal"],
        ["gnome-terminal", "konsole", "xfce4-terminal", "tilix", "kitty", "alacritty", "xterm"],
        "terminal",
        0,
    ),
    (
        "editor",
        "Text Editor",
        ["accessories-text-editor", "org.gnome.TextEditor", "gedit", "xed", "kate", "mousepad"],
        ["gnome-text-editor", "gedit", "xed", "kate", "mousepad", "featherpad"],
        "editor",
        0,
    ),
    (
        "store",
        "Software",
        ["system-software-install", "org.gnome.Software", "mintinstall", "plasmadiscover", "software-store"],
        ["gnome-software", "mintinstall", "plasma-discover", "pamac-manager", "synaptic"],
        "software",
        0,
    ),
    (
        "settings",
        "Settings",
        ["preferences-system", "gnome-control-center", "cinnamon-preferences-desktop", "preferences-desktop"],
        ["gnome-control-center", "cinnamon-settings", "systemsettings", "xfce4-settings-manager"],
        "settings",
        0,
    ),
    (
        "trash",
        "Trash",
        ["user-trash-full", "user-trash"],
        ["nemo trash:///", "nautilus trash:///", "dolphin trash:///", "thunar trash:///", "xdg-open trash:///"],
        "trash",
        0,
    ),
]


def detect_first_command(candidates):
    for cmd in candidates:
        exe = cmd.split()[0]
        if shutil.which(exe):
            return cmd, exe
    return candidates[0], candidates[0].split()[0]

DESKTOP_DIRS = [
    Path("/usr/share/applications"),
    Path("/usr/local/share/applications"),
    Path.home() / ".local/share/applications",
    Path("/var/lib/flatpak/exports/share/applications"),
    Path.home() / ".local/share/flatpak/exports/share/applications",
]

FIELD_CODE_RE = re.compile(r"\s+%[fFuUdDnNickvm]")


def get_cmd_output(cmd):
    try:
        return subprocess.check_output(cmd, stderr=subprocess.DEVNULL, text=True).strip()
    except Exception:
        return ""


def get_preferred_themes():
    active = get_cmd_output(["gsettings", "get", "org.cinnamon.desktop.interface", "icon-theme"]).strip().strip("'\"")
    themes = []
    icon_roots = [
        Path.home() / ".local/share/icons",
        Path.home() / ".icons",
        Path("/usr/share/icons"),
    ]
    for t in [active, "Mint-Y-Sand", "Mint-Y", "ePapirus", "Papirus", "Mint-L", "Adwaita", "hicolor", "Humanity"]:
        if not t or t in themes:
            continue
        if any((r / t).is_dir() for r in icon_roots):
            themes.append(t)
    return themes


def find_icon_file(icon_names, themes):
    sizes = [
        "1024x1024", "512x512", "512", "256x256", "256", "192x192", "160x160",
        "128x128", "128", "96x96", "96", "72x72", "64x64", "64", "48x48", "48",
        "36x36", "32x32", "scalable",
    ]
    categories = ["apps", "places", "actions", "categories", "devices", "status"]
    exts = [".png", ".svg"]

    icon_roots = [
        Path.home() / ".local/share/icons",
        Path.home() / ".icons",
        Path.home() / ".local/share/flatpak/exports/share/icons",
        Path("/var/lib/flatpak/exports/share/icons"),
        Path("/usr/share/icons"),
    ]

    for name in icon_names:
        if not name:
            continue
        p = Path(name)
        if p.is_absolute() and p.exists():
            return p
        variants = [name]
        if name.lower() != name:
            variants.append(name.lower())
        for v in variants:
            for root in icon_roots:
                if not root.is_dir():
                    continue
                for theme in themes:
                    theme_dir = root / theme
                    if not theme_dir.is_dir():
                        continue
                    for size in sizes:
                        for cat in categories:
                            for ext in exts:
                                for cand in (
                                    theme_dir / size / cat / f"{v}{ext}",
                                    theme_dir / cat / size / f"{v}{ext}",
                                    theme_dir / size / f"{v}{ext}",
                                ):
                                    if cand.exists():
                                        return cand
            for ext in exts:
                pix = Path("/usr/share/pixmaps") / f"{v}{ext}"
                if pix.exists():
                    return pix
    # Fallback: fuzzy search inside /opt for AppImage/Electron app icons (e.g. Antigravity)
    for name in icon_names:
        if not name or len(name) < 3:
            continue
        token = name.lower().replace("-app", "")
        opt_dir = Path("/opt")
        if opt_dir.is_dir():
            for match in opt_dir.rglob(f"*{token}*.png"):
                if "icon" in str(match).lower() or "resources" in str(match).lower() or match.parent.parent == opt_dir:
                    return match
    return None


def convert_to_png(src_path, dst_path, size=256):
    if src_path.suffix.lower() == ".png":
        img = Image.open(src_path).convert("RGBA")
        if img.size != (size, size):
            img = img.resize((size, size), Image.Resampling.LANCZOS)
        img.save(dst_path, "PNG")
        return True

    if shutil.which("rsvg-convert"):
        res = subprocess.run(
            ["rsvg-convert", "-w", str(size), "-h", str(size), str(src_path), "-o", str(dst_path)],
            stderr=subprocess.DEVNULL,
        )
        if res.returncode == 0 and dst_path.exists():
            return True

    try:
        import gi
        gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import GdkPixbuf
        pix = GdkPixbuf.Pixbuf.new_from_file_at_scale(str(src_path), size, size, True)
        pix.savev(str(dst_path), "png", [], [])
        return True
    except Exception:
        pass
    return False


def make_fallback_icon(dst_path, label, size=256):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    # Deterministic pleasant hue from label hash
    h = sum(ord(c) * (i + 7) for i, c in enumerate(label)) % 360
    import colorsys
    r1, g1, b1 = [int(x * 255) for x in colorsys.hsv_to_rgb(h / 360.0, 0.58, 0.96)]
    r2, g2, b2 = [int(x * 255) for x in colorsys.hsv_to_rgb(((h + 32) % 360) / 360.0, 0.68, 0.72)]
    px = img.load()
    for y in range(size):
        t = y / max(1, size - 1)
        for x in range(size):
            px[x, y] = (
                int(r1 * (1 - t) + r2 * t),
                int(g1 * (1 - t) + g2 * t),
                int(b1 * (1 - t) + b2 * t),
                255,
            )
    letter = (label[:1] or "?").upper()
    font = load_truetype_font(int(size * 0.52))
    bbox = draw.textbbox((0, 0), letter, font=font)
    tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
    draw.text(((size - tw) / 2 - bbox[0], (size - th) / 2 - bbox[1]), letter, fill=(255, 255, 255, 245), font=font)
    img.save(dst_path, "PNG")


def load_truetype_font(px_size):
    candidates = [
        "/usr/share/fonts/truetype/noto/NotoSans-Medium.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-M.ttf",
        "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    ]
    for p in candidates:
        if Path(p).exists():
            try:
                return ImageFont.truetype(p, px_size)
            except Exception:
                pass
    return ImageFont.load_default()


def generate_font_atlas():
    # 16x6 grid covering ASCII 32 (' ') to 127
    cell_w, cell_h = 48, 64
    cols, rows = 16, 6
    atlas = Image.new("RGBA", (cell_w * cols, cell_h * rows), (0, 0, 0, 0))
    draw = ImageDraw.Draw(atlas)
    font = load_truetype_font(42)

    for code in range(32, 128):
        idx = code - 32
        col = idx % cols
        row = idx // cols
        ch = chr(code)
        x0 = col * cell_w
        y0 = row * cell_h
        bbox = draw.textbbox((0, 0), ch, font=font)
        tw = bbox[2] - bbox[0]
        # Baseline aligned vertically across all glyphs
        draw.text((x0 + (cell_w - tw) / 2 - bbox[0], y0 + 10), ch, fill=(255, 255, 255, 255), font=font)

    atlas.save(FONT_PNG, "PNG")
    print(f"Wrote font atlas: {FONT_PNG}")


def resolve_wallpaper():
    uri = get_cmd_output(["gsettings", "get", "org.cinnamon.desktop.background", "picture-uri"]).strip().strip("'\"")
    if uri.startswith("file://"):
        path = Path(urllib.parse.unquote(uri[7:]))
        if path.exists():
            return path
    for fb in (
        Path("/usr/share/backgrounds/linuxmint/default_background.jpg"),
        Path("/usr/share/backgrounds/linuxmint/sele_ring.jpg"),
    ):
        if fb.exists():
            return fb.resolve()
    return None


def prepare_wallpaper():
    wp = resolve_wallpaper()
    out_path = ASSETS_DIR / "wallpaper.png"
    if wp is not None:
        print(f"Wallpaper: {wp}")
        img = Image.open(wp).convert("RGBA")
        if img.width > 1920:
            new_h = int(img.height * (1920 / img.width))
            img = img.resize((1920, new_h), Image.Resampling.LANCZOS)
        img.save(out_path, "PNG")
    else:
        img = Image.new("RGBA", (1920, 1080), (40, 30, 80, 255))
        img.save(out_path, "PNG")


def clean_field(s):
    return (s or "").replace("|", " ").replace("\n", " ").replace("\r", " ").strip()


def scan_all_apps():
    seen = {}
    for d in DESKTOP_DIRS:
        if not d.is_dir():
            continue
        for f in sorted(d.glob("*.desktop")):
            cp = configparser.ConfigParser(interpolation=None)
            try:
                cp.read(f, encoding="utf-8")
            except Exception:
                continue
            if "Desktop Entry" not in cp:
                continue
            sec = cp["Desktop Entry"]
            if sec.get("Type", "") != "Application":
                continue
            if sec.get("NoDisplay", "").lower() == "true":
                continue
            if sec.get("Hidden", "").lower() == "true":
                continue
            name = clean_field(sec.get("Name", ""))
            exec_cmd = clean_field(FIELD_CODE_RE.sub("", sec.get("Exec", "")))
            icon = clean_field(sec.get("Icon", ""))
            wm_class = clean_field(sec.get("StartupWMClass", ""))
            app_id = clean_field(f.stem)
            if not name or not exec_cmd:
                continue
            if not wm_class:
                wm_class = app_id.lower()
            seen[app_id] = f"{app_id}|{name}|{icon}|{exec_cmd}|{wm_class.lower()}"

    APPS_DB.write_text("\n".join(sorted(seen.values())) + "\n", encoding="utf-8")
    print(f"Indexed {len(seen)} installed apps -> {APPS_DB}")


def ensure_pinned_and_icons(themes):
    ICONS_DIR.mkdir(parents=True, exist_ok=True)
    if not PINNED_CONF.exists():
        lines = []
        for key, title, names, exec_candidates, wm_hint, badge in DEFAULT_PINNED:
            exec_cmd, detected_exe = detect_first_command(exec_candidates)
            wm_class = "trash" if key == "trash" else detected_exe.lower()
            dst = ICONS_DIR / f"{key}.png"
            src = find_icon_file(names, themes)
            if not (src and convert_to_png(src, dst, 256)):
                make_fallback_icon(dst, title, 256)
            print(f"  [{key}] {exec_cmd} | {src if src else 'fallback'} -> {dst.name}")
            lines.append(f"{key}|{title}|{dst}|{exec_cmd}|{wm_class}|{badge}")
        PINNED_CONF.write_text("\n".join(lines) + "\n", encoding="utf-8")
        print(f"Wrote {PINNED_CONF}")
    else:
        # Ensure all pinned icons exist on disk
        for raw in PINNED_CONF.read_text(encoding="utf-8").splitlines():
            parts = raw.split("|")
            if len(parts) < 5:
                continue
            key, title, path_str = parts[0], parts[1], parts[2]
            dst = Path(path_str)
            if not dst.exists():
                src = find_icon_file([key, title.lower()], themes)
                if not (src and convert_to_png(src, dst, 256)):
                    make_fallback_icon(dst, title, 256)


def cli_lookup_icon(icon_name, out_png):
    ASSETS_DIR.mkdir(parents=True, exist_ok=True)
    ICONS_DIR.mkdir(parents=True, exist_ok=True)
    themes = get_preferred_themes()
    dst = Path(out_png)
    candidates = [icon_name, icon_name.lower()]
    if "-" in icon_name:
        candidates.append(icon_name.split("-")[0].lower())
    if "." in icon_name:
        candidates.append(icon_name.split(".")[-1].lower())
    src = find_icon_file(candidates, themes)
    if src and convert_to_png(src, dst, 256):
        return 0
    make_fallback_icon(dst, icon_name, 256)
    return 0


def cli_refresh_icons():
    themes = get_preferred_themes()
    default_map = {k: names for k, _, names, _, _, _ in DEFAULT_PINNED}
    # Re-resolve every pinned icon from the newly active system icon theme
    if PINNED_CONF.exists():
        for raw in PINNED_CONF.read_text(encoding="utf-8").splitlines():
            parts = raw.split("|")
            if len(parts) < 5:
                continue
            key, title, path_str = parts[0], parts[1], parts[2]
            dst = Path(path_str)
            candidates = list(default_map.get(key, []))
            candidates.extend([key, title.lower(), parts[4].lower()])
            src = find_icon_file(candidates, themes)
            if src:
                convert_to_png(src, dst, 256)
    print(f"Refreshed icons using theme: {themes[0] if themes else 'default'}")
    return 0


def cli_parse_desktop(desktop_path):
    p = Path(desktop_path)
    if not p.exists():
        return 1
    cp = configparser.ConfigParser(interpolation=None)
    try:
        cp.read(p, encoding="utf-8")
    except Exception:
        return 1
    if "Desktop Entry" not in cp:
        return 1
    sec = cp["Desktop Entry"]
    name = clean_field(sec.get("Name", p.stem))
    exec_cmd = clean_field(FIELD_CODE_RE.sub("", sec.get("Exec", "")))
    icon = clean_field(sec.get("Icon", ""))
    wm_class = clean_field(sec.get("StartupWMClass", "") or p.stem).lower()
    key = re.sub(r"[^a-zA-Z0-9_-]", "_", p.stem.lower())
    if not name or not exec_cmd:
        return 1

    ICONS_DIR.mkdir(parents=True, exist_ok=True)
    dst = ICONS_DIR / f"pin_{key}.png"
    themes = get_preferred_themes()
    src = find_icon_file([icon, p.stem, wm_class], themes)
    if not (src and convert_to_png(src, dst, 256)):
        make_fallback_icon(dst, name, 256)
    print(f"{key}|{name}|{dst}|{exec_cmd}|{wm_class}|0")
    return 0


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "--icon":
        raise SystemExit(cli_lookup_icon(sys.argv[2], sys.argv[3]))
    if len(sys.argv) >= 2 and sys.argv[1] == "--refresh-icons":
        raise SystemExit(cli_refresh_icons())
    if len(sys.argv) >= 3 and sys.argv[1] == "--add-desktop":
        raise SystemExit(cli_parse_desktop(sys.argv[2]))

    ASSETS_DIR.mkdir(parents=True, exist_ok=True)
    ICONS_DIR.mkdir(parents=True, exist_ok=True)

    themes = get_preferred_themes()
    print(f"Icon themes: {', '.join(themes[:5])}")
    prepare_wallpaper()
    generate_font_atlas()
    scan_all_apps()
    ensure_pinned_and_icons(themes)


if __name__ == "__main__":
    main()
