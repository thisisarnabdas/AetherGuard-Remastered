#!/bin/sh

set -eu

ARCH=$(uname -m)

echo "Installing package dependencies..."
echo "---------------------------------------------------------------"
pacman -Syu --noconfirm \
	base-devel \
	botan \
	cmake \
	curl \
	git \
	ninja \
	patchelf \
	qt6-base \
	qt6-declarative \
	qt6-wayland \
	qt6-tools \
	xorg-server-xvfb

echo "Installing debloated packages..."
echo "---------------------------------------------------------------"
get-debloated-pkgs --add-mesa --prefer-nano

echo "Fetching bundled Syncthing..."
echo "---------------------------------------------------------------"
bash ./scripts/fetch-syncthing.sh

echo "Building AetherGuard..."
echo "---------------------------------------------------------------"
cmake -S . -B build -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
cmake --install build

# Version for make-appimage.sh / the release workflow
# (project(... VERSION x.y.z) — not cmake_minimum_required)
grep -m1 -A1 '^project(AetherGuard' CMakeLists.txt | grep -o '[0-9]\+\.[0-9]\+\.[0-9]\+' > ~/version
cat ~/version
