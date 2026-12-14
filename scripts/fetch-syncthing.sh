#!/usr/bin/env bash
# Downloads a Syncthing release into bundled-syncthing/ so CMake bundles
# it next to AetherGuard (desktop) or into the APK (Android).
# Requires network access.
#
# Usage:
#   ./scripts/fetch-syncthing.sh            # host Linux binary -> bundled-syncthing/syncthing
#   ./scripts/fetch-syncthing.sh --android  # Android arm64 binary -> bundled-syncthing/libsyncthing.so
#
# The Android file is the regular linux-arm64 Syncthing build: it is a
# static (CGO-free) Go executable, so it runs on Android's kernel as-is
# when placed in the APK's native library directory. CMake picks it up
# via QT_ANDROID_EXTRA_LIBS.
#
# Set SYNCTHING_VERSION=v1.30.0 to pin a version instead of "latest"
# (resolved via the releases/latest redirect, no API rate limits).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p bundled-syncthing

if [ "${1:-}" = "--android" ]; then
    ST_ARCH=arm64
    DEST="bundled-syncthing/libsyncthing.so"
else
    ARCH=$(uname -m)
    case "$ARCH" in
      x86_64) ST_ARCH=amd64 ;;
      aarch64|arm64) ST_ARCH=arm64 ;;
      *) echo "Unsupported arch: $ARCH" >&2; exit 1 ;;
    esac
    DEST="bundled-syncthing/syncthing"
fi

TAG="${SYNCTHING_VERSION:-}"
if [ -z "$TAG" ]; then
    TAG=$(curl -fsSLI -o /dev/null -w '%{url_effective}' \
          https://github.com/syncthing/syncthing/releases/latest \
          | sed 's/.*\/tag\///;s/[[:space:]]*$//')
fi
ASSET="syncthing-linux-${ST_ARCH}-${TAG}.tar.gz"
echo "Syncthing ${TAG} — ${ASSET}"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
curl -fsSL "https://github.com/syncthing/syncthing/releases/download/${TAG}/${ASSET}" -o "$TMP/st.tar.gz"
tar -xzf "$TMP/st.tar.gz" -C "$TMP"
install -m 0755 "$TMP/syncthing-linux-${ST_ARCH}-${TAG}/syncthing" "$DEST"
echo "Bundled: $(pwd)/$DEST"
