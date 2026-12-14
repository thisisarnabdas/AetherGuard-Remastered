#!/usr/bin/env bash
# MSYS2 UCRT64 build (Qt 6.12 + Botan 3) -> build-windows/AetherGuard.exe
# with windeployqt runtime (sync is built into the app), then CPack NSIS/ZIP.
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH=/ucrt64/bin:$PATH

cmake -S . -B build-windows -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/ucrt64
cmake --build build-windows -j

echo "Executable: $(pwd)/build-windows/AetherGuard.exe"
if command -v makensis >/dev/null 2>&1; then
  (cd build-windows && cpack -G NSIS)
  (cd build-windows && cpack -G ZIP)
  ls -lh build-windows/AetherGuard-*-windows-x64*
else
  echo "NSIS not found — portable tree is ready in build-windows/ (AetherGuard.exe + deployed Qt runtime)."
  echo "Install NSIS (https://nsis.sourceforge.io) and run: (cd build-windows && cpack -G NSIS)"
fi
