# AetherDock for Windows 10/11 (Early Source Port)

A native Win32 + DWM + OpenGL port of **AetherDock** bringing the same **4-edge positioning (`Bottom` / `Top` / `Left` / `Right`)**, **auto-hide**, and **squash-and-stretch spring physics** to Windows.

> **Note:** This Windows port is provided as ready-to-build source code. On Linux it is not compiled/executed directly; build it on Windows 10/11 using **MSYS2 / MinGW-w64** or **CMake + MSVC**.

## Build on Windows

### Option A — MinGW-w64 (MSYS2)
```powershell
gcc -O2 -mwindows main_win32.c -o aetherdock.exe -lopengl32 -ldwmapi -lshell32 -lgdi32 -luser32 -ladvapi32 -lm
```

### Option B — CMake (MSVC or MinGW)
```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Run on Windows Startup Automatically

### Option A — One-Click Script (Recommended)
Place `aetherdock.exe` next to `install_startup_windows.bat` and run:
```powershell
.\install_startup_windows.bat
```
To disable startup later:
```powershell
.\install_startup_windows.bat --remove
```

### Option B — Manual Windows Startup Folder
1. Press **`Win + R`**, type `shell:startup`, and press **Enter**.
2. Create a shortcut to `aetherdock.exe` inside that folder.

## Controls
- **`P`** — Cycle dock edge (`Bottom → Top → Left → Right`)
- **`H`** — Toggle auto-hide
- **`1` / `2`** — Switch Light / Dark glass
- **`S`** — Register AetherDock in Windows Startup
- **`Esc` / `Q`** — Quit
