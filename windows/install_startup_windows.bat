@echo off
setlocal
set "EXE_PATH=%~dp0aetherdock.exe"

if /I "%~1"=="--remove" (
    reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v "AetherDock" /f >nul 2>&1
    echo Removed AetherDock from Windows startup.
    exit /b 0
)

if not exist "%EXE_PATH%" (
    echo Error: aetherdock.exe not found in %~dp0
    echo Build it first using CMake or MinGW-w64. See README_WINDOWS.md.
    exit /b 1
)

reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v "AetherDock" /t REG_SZ /d "\"%EXE_PATH%\"" /f
echo Added AetherDock to Windows startup!
echo To remove later, run: install_startup_windows.bat --remove
