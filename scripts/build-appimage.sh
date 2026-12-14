#!/usr/bin/env bash
# Builds AetherGuard + bundles Syncthing + packs an AppImage (Linux).
# Must run on Linux. Dependencies (Debian/Ubuntu):
#   sudo apt install build-essential cmake ninja-build libbotan-3-dev \
#       libgl1-mesa-dev libwayland-dev wayland-protocols libxkbcommon-dev \
#       patchelf
# Qt 6.12: install via aqtinstall (keeps the Wayland platform + QML modules):
#   pip install aqtinstall
#   aqt install-qt linux desktop 6.12.0 gcc_64 -m qtwayland --outputdir ~/Qt
# then:  export CMAKE_PREFIX_PATH=$HOME/Qt/6.12.0/gcc_64
set -euo pipefail
cd "$(dirname "$0")/.."

BUILD=build-appimage
cmake -S . -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr \
  "${CMAKE_PREFIX_PATH:+-DCMAKE_PREFIX_PATH=$CMAKE_PREFIX_PATH}"
cmake --build "$BUILD" -j"$(nproc)"
DESTDIR="$PWD/$BUILD/appdir" cmake --install "$BUILD"

APPDIR="$PWD/$BUILD/appdir"
# Bundled binary is installed next to the executable by CMake when present.
if [ ! -x "$APPDIR/usr/bin/syncthing" ]; then
  echo "WARNING: no bundled syncthing found — run scripts/fetch-syncthing.sh first" >&2
fi

# linuxdeploy + its Qt plugin (fetched on first use)
mkdir -p "$BUILD/tools"
if [ ! -x "$BUILD/tools/linuxdeploy-x86_64.AppImage" ]; then
  curl -fsSL -o "$BUILD/tools/linuxdeploy-x86_64.AppImage" \
    https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
  chmod +x "$BUILD/tools/linuxdeploy-x86_64.AppImage"
fi
if [ ! -x "$BUILD/tools/linuxdeploy-plugin-qt-x86_64.AppImage" ]; then
  curl -fsSL -o "$BUILD/tools/linuxdeploy-plugin-qt-x86_64.AppImage" \
    https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
  chmod +x "$BUILD/tools/linuxdeploy-plugin-qt-x86_64.AppImage"
fi

export OUTPUT="AetherGuard-$(grep -m1 'VERSION' CMakeLists.txt >/dev/null; sed -n 's/.*VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt | head -1)-x86_64.AppImage"
OUTPUT="AetherGuard-x86_64.AppImage"
APPIMAGE_EXTRACT_AND_RUN=1 "$BUILD/tools/linuxdeploy-x86_64.AppImage" \
  --appdir "$APPDIR" \
  --executable "$APPDIR/usr/bin/syncthing" \
  --plugin qt \
  --output appimage
echo "Done: $OUTPUT"
