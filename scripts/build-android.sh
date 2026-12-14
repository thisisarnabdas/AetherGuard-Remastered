#!/usr/bin/env bash
# Builds the Android APK (arm64-v8a — the only Android ABI we ship)
# with the NDK Clang toolchain, a Qt 6.8+ Android kit and Botan 3.
# POSIX counterpart of scripts/build-android.ps1 — see docs/android.md.
#
# Environment:
#   QT_ANDROID_DIR   Qt Android kit dir (e.g. ~/Qt/6.12.0/android_arm64_v8a)
#   ANDROID_NDK_ROOT NDK root (or ANDROID_SDK_ROOT with an ndk/ bundle)
#   VCPKG_ROOT       vcpkg checkout (installed/<triplet> is searched)
#   JAVA_HOME        JDK 17 (needed by androiddeployqt/Gradle)
# Args:
#   --abi arm64-v8a   --api 26   --botan-dir <dir>   --type Release
set -euo pipefail

ABI="${ANDROID_ABI:-arm64-v8a}"
API=26
BUILD_TYPE=Release
BOTAN_DIR_ARG=""
while [ $# -gt 0 ]; do
    case "$1" in
        --abi) ABI="$2"; shift 2 ;;
        --api) API="$2"; shift 2 ;;
        --type) BUILD_TYPE="$2"; shift 2 ;;
        --botan-dir) BOTAN_DIR_ARG="$2"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

case "$ABI" in
    arm64-v8a) TRIPLET=arm64-android; QT_ARCH=android_arm64_v8a ;;
    *) echo "unsupported ABI: $ABI (only arm64-v8a is built)" >&2; exit 2 ;;
esac

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

fail() { echo "error: $*" >&2; exit 1; }

NDK_DIR="${ANDROID_NDK_ROOT:-}"
if [ -z "$NDK_DIR" ] && [ -n "${ANDROID_SDK_ROOT:-}" ]; then
    NDK_DIR="$(ls -d "$ANDROID_SDK_ROOT"/ndk/*/ 2>/dev/null | sort -V | tail -1)"
fi
[ -n "$NDK_DIR" ] && [ -f "$NDK_DIR/build/cmake/android.toolchain.cmake" ] \
    || fail "Android NDK not found (set ANDROID_NDK_ROOT). See docs/android.md."

QT_DIR="${QT_ANDROID_DIR:-}"
if [ -z "$QT_DIR" ]; then
    QT_DIR="$(ls -d "$HOME"/Qt/*/"$QT_ARCH" /opt/Qt/*/"$QT_ARCH" 2>/dev/null | head -1)"
fi
[ -n "$QT_DIR" ] && [ -d "$QT_DIR/lib/cmake/Qt6" ] \
    || fail "Qt Android kit for $ABI not found (set QT_ANDROID_DIR)."

# Explicit *_DIR vars: with the NDK toolchain loaded, CMAKE_PREFIX_PATH
# alone is re-rooted under the sysroot and find_package misses Qt/Botan.
PREFIX_ARGS=(-DCMAKE_PREFIX_PATH="$QT_DIR" -DQt6_DIR="$QT_DIR/lib/cmake/Qt6")
if [ -n "$BOTAN_DIR_ARG" ]; then
    PREFIX_ARGS+=(-DBotan_DIR="$BOTAN_DIR_ARG")
else
    BOTAN_PREFIX=""
    # Classic-mode vcpkg: <root>/installed/<triplet>; manifest mode:
    # ./vcpkg_installed/<triplet>. Accept both (Botan config lives in
    # share/botan/BotanConfig.cmake).
    for cand in "$ROOT/vcpkg/installed/$TRIPLET" "$ROOT/vcpkg_installed/$TRIPLET" "${VCPKG_ROOT:-}/installed/$TRIPLET"; do
        if find "$cand" -name 'BotanConfig.cmake' 2>/dev/null | grep -q .; then BOTAN_PREFIX="$cand"; break; fi
    done
    [ -n "$BOTAN_PREFIX" ] \
        || fail "Botan 3 for $TRIPLET not found. Run: vcpkg install botan:$TRIPLET --triplet $TRIPLET (or pass --botan-dir)."
    PREFIX_ARGS+=(-DCMAKE_PREFIX_PATH="$BOTAN_PREFIX")
    BOTAN_CFG="$(find "$BOTAN_PREFIX" -name 'BotanConfig.cmake' | head -1)"
    [ -n "$BOTAN_CFG" ] && PREFIX_ARGS+=(-DBotan_DIR="$(dirname "$BOTAN_CFG")")
fi

command -v cmake >/dev/null || fail "cmake not found in PATH"
command -v ninja >/dev/null || fail "ninja not found in PATH"
[ -n "${JAVA_HOME:-}" ] || echo "warning: JAVA_HOME unset — androiddeployqt/Gradle need JDK 17." >&2

# Prefer Qt's toolchain file (chains the NDK toolchain and sets the
# find root / host path correctly); fall back to the plain NDK one.
TOOLCHAIN_FILE="$NDK_DIR/build/cmake/android.toolchain.cmake"
if [ -f "$QT_DIR/lib/cmake/Qt6/qt.toolchain.cmake" ]; then
    TOOLCHAIN_FILE="$QT_DIR/lib/cmake/Qt6/qt.toolchain.cmake"
    QT_HOST_PATH="${QT_HOST_PATH:-$(dirname "$QT_DIR")/gcc_64}"
    [ -d "$QT_HOST_PATH" ] && PREFIX_ARGS+=(-DQT_HOST_PATH="$QT_HOST_PATH")
    PREFIX_ARGS+=(-DANDROID_NDK_ROOT="$NDK_DIR")
fi

BUILD_DIR="build-android/$ABI"
cmake -S . -B "$BUILD_DIR" -G Ninja \
    "-DCMAKE_TOOLCHAIN_FILE=$TOOLCHAIN_FILE" \
    "-DANDROID_ABI=$ABI" \
    "-DANDROID_PLATFORM=android-$API" \
    "-DCMAKE_BUILD_TYPE=$BUILD_TYPE" \
    "${PREFIX_ARGS[@]}"

cmake --build "$BUILD_DIR" --target aetherguard -j

APK="$(find "$BUILD_DIR" -name '*.apk' -newer "$BUILD_DIR/CMakeCache.txt" 2>/dev/null | head -1)"
[ -n "$APK" ] || APK="$(find "$BUILD_DIR" -name '*.apk' | head -1)"
[ -n "$APK" ] || fail "No APK produced under $BUILD_DIR"
echo ""
echo "APK built: $ROOT/$APK"
echo "Install with:  adb install -r \"$ROOT/$APK\""
