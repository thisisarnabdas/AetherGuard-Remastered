# Builds AetherGuard with MSYS2 UCRT64 (Qt 6.12 + Botan 3), deploys the Qt
# runtime with windeployqt, and (if NSIS is installed) produces
# AetherGuard-<version>-windows-x64-setup.exe plus a portable ZIP.
#
# One-time setup in MSYS2 UCRT64 shell:
#   pacman -S mingw-w64-ucrt-x86_64-qt6 mingw-w64-ucrt-x86_64-botan \
#             mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
# Then either run this script from PowerShell, or from the UCRT64 shell:
#   ./scripts/build-windows.sh
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build-windows'
$bash = 'C:\msys64\usr\bin\bash.exe'
if (-not (Test-Path $bash)) { $bash = (Get-Command msys2_shell.cmd -ErrorAction SilentlyContinue).Source }
if (-not $bash) { throw 'MSYS2 not found at C:\msys64 — install from https://www.msys2.org' }

Push-Location $root
& $bash -lc "export PATH=/ucrt64/bin:\$PATH; cd '$($root -replace '\\','/')'; bash scripts/build-windows.sh"
Pop-Location
