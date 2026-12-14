#!/usr/bin/env bash
# Downloads the latest Syncthing release for this platform into
# bundled-syncthing/ so CMake bundles it next to AetherGuard (AppImage).
# Requires network access. Usage: ./scripts/fetch-syncthing.sh
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p bundled-syncthing

ARCH=$(uname -m)
case "$ARCH" in
  x86_64) ST_ARCH=amd64 ;;
  aarch64|arm64) ST_ARCH=arm64 ;;
  *) echo "Unsupported arch: $ARCH" >&2; exit 1 ;;
esac

TAG=$(curl -fsSL https://api.github.com/repos/syncthing/syncthing/releases/latest \
      | grep '"tag_name"' | head -1 | sed 's/.*: *"\(.*\)".*/\1/')
ASSET="syncthing-linux-${ST_ARCH}-${TAG}.tar.gz"
echo "Syncthing ${TAG} — ${ASSET}"
TMP=$(mktemp -d)
curl -fsSL "https://github.com/syncthing/syncthing/releases/download/${TAG}/${ASSET}" -o "$TMP/st.tar.gz"
tar -xzf "$TMP/st.tar.gz" -C "$TMP"
install -m 0755 "$TMP/syncthing-linux-${ST_ARCH}-${TAG}/syncthing" bundled-syncthing/syncthing
echo "Bundled: $(pwd)/bundled-syncthing/syncthing"
