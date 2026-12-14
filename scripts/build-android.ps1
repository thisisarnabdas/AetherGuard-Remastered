# Builds the Android APK (arm64-v8a — the only Android ABI we ship)
# with the NDK Clang toolchain, a Qt 6.8+ Android kit and Botan 3.
#
# Prerequisites (see docs/android.md):
#   * Qt 6.8+ with the Android arm64-v8a kit installed
#     (Qt Online Installer), JDK 17
#   * Android SDK + NDK r26+ (ANDROID_NDK_ROOT / ANDROID_SDK_ROOT)
#   * Botan for Android, e.g. via vcpkg:
#       vcpkg install botan:arm64-android --triplet arm64-android
#
# Examples:
#   scripts\build-android.ps1
#   scripts\build-android.ps1 -QtDir C:\Qt\6.12.0\android_arm64_v8a `
#       -BotanDir C:\src\vcpkg_installed\arm64-android\lib\cmake\Botan-3.12
#
# Output: build-android\<abi>\AetherGuard.apk  (install with:
#   adb install -r build-android\<abi>\AetherGuard.apk)
param(
    [ValidateSet('arm64-v8a')]
    [string]$Abi = 'arm64-v8a',
    [int]$Api = 26,
    [string]$QtDir = $env:QT_ANDROID_DIR,
    [string]$NdkDir = $env:ANDROID_NDK_ROOT,
    [string]$BotanDir = '',
    [string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

function Require-Path($path, $what) {
    if (-not $path -or -not (Test-Path $path)) {
        throw "$what not found ('$path'). See docs/android.md for setup."
    }
}

# --- Toolchain / Qt / Botan discovery --------------------------------------
if (-not $NdkDir -and $env:ANDROID_SDK_ROOT) {
    $ndk = Join-Path $env:ANDROID_SDK_ROOT 'ndk'
    $NdkDir = (Get-ChildItem $ndk -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1).FullName
}
Require-Path $NdkDir 'Android NDK (set ANDROID_NDK_ROOT)'
$toolchain = Join-Path $NdkDir 'build\cmake\android.toolchain.cmake'
Require-Path $toolchain 'NDK toolchain file'

if (-not $QtDir) {
    $qtArch = 'android_arm64_v8a'
    foreach ($base in @('C:\Qt', "$env:USERPROFILE\Qt")) {
        if (Test-Path $base) {
            $QtDir = (Get-ChildItem $base -Directory -ErrorAction SilentlyContinue |
                ForEach-Object { Join-Path $_.FullName $qtArch } |
                Where-Object { Test-Path (Join-Path $_ 'lib\cmake\Qt6') } |
                Select-Object -First 1)
            if ($QtDir) { break }
        }
    }
}
Require-Path (Join-Path $QtDir 'lib\cmake\Qt6') "Qt Android kit for $Abi (pass -QtDir or set QT_ANDROID_DIR)"
if (-not $env:JAVA_HOME) {
    Write-Warning 'JAVA_HOME is not set — androiddeployqt/Gradle need JDK 17.'
}

$triplet = 'arm64-android'
# Explicit *_DIR vars: with the NDK toolchain loaded, CMAKE_PREFIX_PATH
# alone is re-rooted under the sysroot and find_package misses Qt/Botan.
$prefixArgs = @("-DCMAKE_PREFIX_PATH=$QtDir", "-DQt6_DIR=$(Join-Path $QtDir 'lib\cmake\Qt6')")
if ($BotanDir) {
    Require-Path $BotanDir 'Botan_DIR'
    $prefixArgs += "-DBotan_DIR=$BotanDir"
} else {
    # Classic-mode vcpkg installs to <vcpkg-root>/installed/<triplet>;
    # manifest mode uses ./vcpkg_installed/<triplet>. Accept both.
    $candidates = @(
        (Join-Path $root "vcpkg\installed\$triplet"),
        (Join-Path $root "vcpkg_installed\$triplet"),
        (Join-Path $env:VCPKG_ROOT "installed\$triplet")
    ) | Where-Object { $_ -and (Test-Path (Join-Path $_ 'share\botan\BotanConfig.cmake')) }
    if ($candidates) {
        $prefixArgs += "-DCMAKE_PREFIX_PATH=$($candidates[0])"
        $botanCfg = Get-ChildItem $candidates[0] -Recurse -Filter 'BotanConfig.cmake' |
            Select-Object -First 1
        if ($botanCfg) {
            $prefixArgs += "-DBotan_DIR=$($botanCfg.DirectoryName)"
        }
    } else {
        throw "Botan 3 for $triplet not found. Run: vcpkg install botan:$triplet --triplet $triplet  (or pass -BotanDir). See docs/android.md."
    }
}

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake -and (Test-Path 'C:\msys64\ucrt64\bin\cmake.exe')) {
    $cmake = 'C:\msys64\ucrt64\bin\cmake.exe'
}
Require-Path $cmake 'CMake'

# Prefer Qt's toolchain file (chains the NDK toolchain and sets the
# find root / host path correctly); fall back to the plain NDK one.
$qtToolchain = Join-Path $QtDir 'lib\cmake\Qt6\qt.toolchain.cmake'
if (Test-Path $qtToolchain) {
    $toolchain = $qtToolchain
    $hostQt = $env:QT_HOST_PATH
    if (-not $hostQt) {
        $sibling = Join-Path (Split-Path $QtDir -Parent) 'gcc_64'
        if (Test-Path $sibling) { $hostQt = $sibling }
    }
    if ($hostQt) { $prefixArgs += "-DQT_HOST_PATH=$hostQt" }
    $prefixArgs += "-DANDROID_NDK_ROOT=$NdkDir"
}

# --- Configure + build -------------------------------------------------------
$build = Join-Path $root "build-android\$Abi"
Push-Location $root
& $cmake -S . -B $build -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
    "-DANDROID_ABI=$Abi" `
    "-DANDROID_PLATFORM=android-$Api" `
    "-DCMAKE_BUILD_TYPE=$Configuration" `
    $prefixArgs
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }

& $cmake --build $build --target aetherguard -j
if ($LASTEXITCODE -ne 0) { throw 'Android build failed' }
Pop-Location

$apk = Get-ChildItem $build -Recurse -Filter '*.apk' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $apk) { throw "No APK produced under $build" }
Write-Host ""
Write-Host "APK built: $($apk.FullName)"
Write-Host "Install with:  adb install -r `"$($apk.FullName)`""
