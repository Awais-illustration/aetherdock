<p align="center">
  <img src="packaging/aetherdock.png" width="128" height="128" alt="AetherDock Icon" />
</p>

<h1 align="center">AetherDock</h1>

<p align="center">
  <strong>An iOS-inspired liquid glass dock for Linux (X11) &amp; Windows (10/11) — built with C, OpenGL ES / OpenGL, and custom GLSL shaders.</strong><br/>
  A fun open-source desktop project by <strong>Awais Ali</strong>.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Language-C11-00599C?style=flat-square&logo=c&logoColor=white" alt="C11" />
  <img src="https://img.shields.io/badge/Graphics-OpenGL%20ES%20%2F%20OpenGL%20%2F%20GLSL-5586A4?style=flat-square&logo=opengl&logoColor=white" alt="OpenGL ES / OpenGL / GLSL" />
  <img src="https://img.shields.io/badge/Platform-Linux%20(X11)-FCC624?style=flat-square&logo=linux&logoColor=black" alt="Linux X11" />
  <img src="https://img.shields.io/badge/Platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows&logoColor=white" alt="Windows 10/11" />
  <img src="https://img.shields.io/badge/License-MIT-green?style=flat-square" alt="MIT License" />
</p>

---

## Preview

<p align="center">
  <img src="screenshots/liquid-refraction-wave.jpg" width="100%" alt="AetherDock — Liquid glass refraction & wavy squircle lens" />
</p>

| Light Mode (Hover & Oxygen Bubbles) | Dark Mode (Translucent Glass) |
| :---: | :---: |
| <img src="screenshots/light-mode-hover.png" width="100%" alt="AetherDock Light Mode with hover tooltip and oxygen bubbles" /> | <img src="screenshots/dark-mode.png" width="100%" alt="AetherDock Dark Mode" /> |

<p align="center">
  <img src="screenshots/light-mode-clean.png" width="88%" alt="AetherDock Light Mode clean idle state" />
</p>

---

## Overview

**AetherDock** brings luminous, fluid liquid-glass aesthetics and spring-based motion physics to **Linux (X11) and Windows (10/11)** desktops. Unlike heavy Electron or web-based docks, AetherDock compiles to a tiny **native C binary** powered directly by **OpenGL ES 2.0 (Linux)** and **Win32 + DWM + OpenGL (Windows)**, delivering smooth 60 FPS animations with minimal CPU and memory footprint.

- **Linux (X11):** Ready-to-install `.deb` package and `./install.sh` script for Linux Mint, Ubuntu, Debian, Fedora, Arch, Pop!_OS, and more. On first run, it automatically detects and pins the 7 universal core apps: **Files, Browser, Terminal, Text Editor, Software Manager, Settings, and Trash**.
- **Windows (10/11):** Native Win32 + DWM + OpenGL source port in [`windows/`](windows/README_WINDOWS.md) with 4-edge positioning, auto-hide, squash-and-stretch spring physics, and a one-click startup script.

---

## Features

- **Optical Liquid Glass Shader (GLSL)** — Real-time wallpaper refraction along curved SDF pill edges, subtle chromatic dispersion, flowing caustic silk ribbons, and specular rim highlights.
- **3 Balanced Glass Modes** — Bright crystal-white **Light Glass**, airy translucent frosted **Dark Glass** (no heavy black overlay), and iridescent **Aurora Glass**.
- **Squash-and-Stretch Spring Physics** — Damped harmonic springs drive hover magnification, magnetic push-apart, bouncy launch impulses, and area-preserving squash-and-stretch.
- **Wavy Liquid Squircle Lens** — A fluid glass highlight glides smoothly across icons following your cursor with organic velocity stretching and wave wobble.
- **Oxygen-Bubble & Ice-Glitter Particles** — Delicate micro-bubbles and crystal sparkles drift upward when you move your cursor over the dock.
- **Drag-to-Pin (`XDND v5`)** — Drag any `.desktop` app launcher from your application menu, desktop, or file manager directly onto the dock to pin it.
- **Live Window Tracking (EWMH)** — Tracks open windows via `_NET_CLIENT_LIST` and `_NET_ACTIVE_WINDOW`, displays running dots, dynamically adds unpinned running apps, and supports click-to-launch / focus / minimize.
- **Exact App Icons** — Reads embedded high-resolution X11 `_NET_WM_ICON` icons directly from running windows and searches all standard icon theme directories up to `1024x1024`.
- **Automatic Icon Theme Sync** — Follows your desktop icon theme automatically (Mint-Y, Papirus, ePapirus, Obsidian, Celluloid, Adwaita, etc.) without restarting.
- **Clean Separate Context Menus**
  - **Right-click an icon:** `Open App` / `Focus Window`, `Pin` / `Unpin from Dock`, `Close App` (when running).
  - **Right-click empty dock space:** `Light Glass`, `Dark Glass`, `Aurora Glass`, `Auto-hide`, `Badges`, `Reload Icons`, `Quit Dock`.
- **Flexible 4-Edge Positioning** — Place the dock on the **Bottom, Top, Left, or Right** edge of your screen (saved persistently; cycle with **`P`** or from the main dock menu).
- **True 100% Auto-Hide + 2px Edge Trigger** — Slides completely off-screen when hidden and shrinks its `XFixes` input region to a razor-thin **2px strip** along the screen edge so bottom/side buttons and document lines always stay clickable.
- **Windows 10/11 Source Port Included** — See [`windows/`](windows/README_WINDOWS.md) for the native Win32 + DWM + OpenGL port and startup helper script.

---

## Tech Stack & Tools Used

| Category | Technology / Tool | Role |
| :--- | :--- | :--- |
| **Core Language** | `C11` | Native dock engine, physics simulation, X11 event loop |
| **Windowing** | `X11` (`libx11`, `libxfixes`, `libxext`) | ARGB 32-bit transparent dock window, EWMH tracking, `XDND v5`, click-through input region |
| **GPU Rendering** | `EGL` + `OpenGL ES 2.0` | Hardware-accelerated 60 FPS VSync rendering |
| **Shaders** | `GLSL ES 1.00` | SDF liquid glass pill, refraction, chromatic dispersion, squircle icons, wavy lens, particles |
| **Image Loading** | `libpng16` | Lightweight PNG-to-RGBA texture decoding inside C |
| **Asset & App Scanner** | `Python 3` + `Pillow (PIL)` | Wallpaper export, TrueType font atlas generation, `.desktop` indexing, theme icon resolution |
| **Desktop Integration** | `gsettings`, Freedesktop `.desktop`, `_NET_WM_ICON` | Active wallpaper/theme detection, universal app discovery, exact window icons |
| **Build & Packaging** | `GCC`, `GNU Make`, `dpkg-deb` | Fast native compilation and Debian/Ubuntu/Mint `.deb` package builder |

---

## Requirements

### Runtime Dependencies
- Linux desktop running **X11** with a compositor enabled (Cinnamon, XFCE, MATE, GNOME on Xorg, KDE on X11, Picom, etc.)
- Runtime libraries: `libx11-6`, `libxfixes3`, `libxext6`, `libegl1`, `libgles2`, `libpng16-16`, `python3`, `python3-pil`

### Build Dependencies (Debian / Ubuntu / Linux Mint)
```bash
sudo apt update
sudo apt install build-essential pkg-config libx11-dev libxfixes-dev libxext-dev libegl1-mesa-dev libgles2-mesa-dev libpng-dev python3 python3-pil
```

---

## Installation

### Option 1 — Quick Local Install (Recommended, No `sudo`)
```bash
git clone https://github.com/Awais-illustration/aetherdock.git
cd aetherdock
./install.sh
```
To also start AetherDock automatically on login:
```bash
./install.sh --autostart
```

### Option 2 — Build & Install `.deb` Package (Debian / Ubuntu / Linux Mint)
```bash
git clone https://github.com/Awais-illustration/aetherdock.git
cd aetherdock
./build_deb.sh
sudo apt install ./dist/aetherdock_1.0.0_amd64.deb
```

### Option 3 — Run Directly Without Installing
```bash
git clone https://github.com/Awais-illustration/aetherdock.git
cd aetherdock
./run.sh
```

After installing, launch **AetherDock** from your **Applications Menu** or run `aetherdock` in any terminal.

---

## Usage & Controls

| Action | Behavior |
| :--- | :--- |
| **Hover over dock** | Liquid wavy squircle lens, squash-and-stretch magnification, oxygen bubbles |
| **Left-click closed app** | Bounce animation + launch app |
| **Left-click open app** | Focus/raise window (or minimize if already active) |
| **Drag icon left/right** | Reorder pinned icons (saved automatically) |
| **Drag `.desktop` app onto dock** | Pin any app directly into the dock |
| **Right-click an icon** | Icon menu (`Open`/`Focus`, `Pin`/`Unpin`, `Close App`) |
| **Right-click empty dock area** | Main dock settings (`Light`/`Dark`/`Aurora`, `Auto-hide`, `Badges`, `Reload Icons`, `Quit`) |

### Keyboard Shortcuts (when dock is focused)
| Key | Action |
| :--- | :--- |
| `1` | Switch to **Light Glass** mode |
| `2` | Switch to **Dark Glass** mode |
| `3` | Switch to **Aurora Glass** mode |
| `P` | Cycle dock position (**Bottom → Top → Left → Right**) |
| `H` | Toggle 100% **Auto-hide** (2px edge trigger) |
| `B` | Toggle notification **Badges** |
| `R` | Reload wallpaper & icon textures |
| `Esc` / `Q` | Close menu or quit dock |

---

## Auto-Start Automatically on Login

### On Linux
- **If installed via `./install.sh`:**
  ```bash
  ./install.sh --autostart
  ```
- **If installed via `.deb` package:**
  ```bash
  mkdir -p ~/.config/autostart
  cp /usr/share/applications/aetherdock.desktop ~/.config/autostart/
  ```
- **GUI Method (Linux Mint / Ubuntu / GNOME):** Open **Startup Applications** → click **+** → add `aetherdock`.

### On Windows 10/11
See [`windows/README_WINDOWS.md`](windows/README_WINDOWS.md) to build `aetherdock.exe`, then either:
- Run `windows\install_startup_windows.bat` (adds a `HKCU\...\Run` entry; pass `--remove` to undo), **or**
- Press **`Win + R`** → type `shell:startup` → put a shortcut to `aetherdock.exe` inside that folder.

---

## Uninstall

**If installed via `./install.sh`:**
```bash
cd aetherdock
./uninstall.sh           # keeps your saved pinned icons & settings
./uninstall.sh --purge   # removes everything including user config
```

**If installed via `.deb` package:**
```bash
sudo apt remove aetherdock
rm -rf ~/.local/share/aetherdock   # optional: remove user config
```

---

## Troubleshooting & Common Fixes

### 1. Dock shows a black rectangle instead of transparency
Make sure you are on an **X11 session** (not Wayland) with a compositor running:
```bash
echo "$XDG_SESSION_TYPE"   # should print: x11
```
On lightweight window managers (e.g., Openbox, i3), start `picom` or `xcompmgr`.

### 2. `aetherdock: command not found` after `./install.sh`
Add `~/.local/bin` to your `PATH`:
```bash
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

### 3. Reset dock to fresh universal default icons
```bash
rm -rf ~/.local/share/aetherdock
aetherdock
```

### 4. Icons didn't update after changing wallpaper or icon theme
Right-click empty space on the dock and click **Reload Icons**, or press **`R`**, or run:
```bash
cd ~/.local/share/aetherdock && python3 prepare_assets.py
```

### 5. Build fails with missing headers (`X11/Xlib.h`, `EGL/egl.h`, `png.h`)
Install the development headers listed under [Build Dependencies](#build-dependencies-debian--ubuntu--linux-mint).

---

## Project Structure

```text
aetherdock/
├── src/
│   ├── main.c                  # X11 ARGB window, EWMH tracker, XDND, springs & particle engine
│   ├── shaders.h               # GLSL ES shaders (glass, icons, wavy lens, UI, text, bubbles)
│   ├── png_loader.c / .h       # Zero-bloat libpng16 RGBA texture loader
├── packaging/
│   ├── aetherdock.desktop      # Freedesktop application menu entry
│   ├── aetherdock.png          # Custom 256×256 app icon
│   └── aetherdock-wrapper.sh   # Per-user XDG launcher wrapper
├── prepare_assets.py           # Universal app scanner, icon resolver, font atlas & wallpaper tool
├── make_app_icon.py            # Procedural app icon generator
├── Makefile                    # Native GCC build configuration
├── install.sh / uninstall.sh   # No-sudo local installer & uninstaller
├── build_deb.sh                # Debian / Ubuntu / Linux Mint .deb builder
├── run.sh                      # Quick build-and-run launcher
├── LICENSE                     # MIT License
└── README.md
```

---

## Author

Created by **Awais Ali** ([@Awais-illustration](https://github.com/Awais-illustration)) — a fun experiment bringing liquid glass aesthetics and playful physics to the Linux desktop.

If you enjoyed AetherDock, give it a **star** on GitHub! Contributions, bug reports, and ideas are always welcome.

## License

Licensed under the [MIT License](LICENSE).
