#!/bin/sh

set -eu

ARCH=$(uname -m)
VERSION=$(cat ~/version)
export ARCH VERSION
export OUTPATH=./dist
export OUTNAME="AetherGuard-$VERSION-$ARCH.AppImage"
export ICON=/usr/share/icons/hicolor/scalable/apps/aetherguard.svg
export DESKTOP=/usr/share/applications/aetherguard.desktop

# Deploy dependencies: the app plus its bundled, fully isolated Syncthing
# binary (installed to /usr/bin/syncthing by CMake from the fetched
# release binary). quick-sharun bundles every library both binaries need
# (including dlopened Qt plugins).
quick-sharun /usr/bin/AetherGuard /usr/bin/syncthing

# Turn AppDir into AppImage
quick-sharun --make-appimage

# Test the app for 12 seconds (xvfb is installed for this)
quick-sharun --test ./dist/*.AppImage
