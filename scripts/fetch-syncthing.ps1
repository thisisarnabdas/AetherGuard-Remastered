# Downloads a Syncthing release into bundled-syncthing/ so CMake bundles
# it next to AetherGuard (desktop) or into the APK (Android).
# Requires network access. Usage:
#   pwsh scripts\fetch-syncthing.ps1              # Windows binary -> syncthing.exe
#   pwsh scripts\fetch-syncthing.ps1 -Android     # Android arm64 binary -> libsyncthing.so
# Set SYNCTHING_VERSION=v1.30.0 (or pass -Tag) to pin a version instead
# of resolving "latest" via the releases/latest redirect (no API limits).
param(
    [switch]$Android,
    [string]$Tag = $env:SYNCTHING_VERSION
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dest = Join-Path $root 'bundled-syncthing'
New-Item -ItemType Directory -Force $dest | Out-Null

if (-not $Tag) {
    $loc = (curl.exe -fsSLI https://github.com/syncthing/syncthing/releases/latest |
        Select-String '^location:' | Select-Object -Last 1).Line
    if (-not $loc) { throw 'Could not resolve latest Syncthing tag' }
    $Tag = ($loc.Trim() -split '/')[-1]
}
Write-Host "Syncthing $Tag"

if ($Android) {
    # linux-arm64 asset is a static Go binary: runs on Android as-is.
    $assetName = "syncthing-linux-arm64-$Tag.tar.gz"
    $tarball = Join-Path $env:TEMP $assetName
    curl.exe -fsSL "https://github.com/syncthing/syncthing/releases/download/$Tag/$assetName" -o $tarball
    if ($LASTEXITCODE -ne 0) { throw "Download failed: $assetName" }
    $tmp = Join-Path $env:TEMP ("syncthing-android-" + $Tag)
    New-Item -ItemType Directory -Force $tmp | Out-Null
    tar.exe -xzf $tarball -C $tmp
    if ($LASTEXITCODE -ne 0) { throw 'tar extraction failed' }
    $bin = Get-ChildItem -Recurse $tmp -Filter 'syncthing' | Select-Object -First 1
    if (-not $bin) { throw 'syncthing binary not found in tarball' }
    Copy-Item $bin.FullName (Join-Path $dest 'libsyncthing.so') -Force
    Write-Host "Bundled: $(Join-Path $dest 'libsyncthing.so')"
} else {
    $arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'amd64' }
    $assetName = "syncthing-windows-$arch-$Tag.zip"
    $zip = Join-Path $env:TEMP $assetName
    curl.exe -fsSL "https://github.com/syncthing/syncthing/releases/download/$Tag/$assetName" -o $zip
    if ($LASTEXITCODE -ne 0) { throw "Download failed: $assetName" }
    $tmp = Join-Path $env:TEMP ("syncthing-w-" + $Tag)
    Expand-Archive $zip -DestinationPath $tmp -Force
    $exe = Get-ChildItem -Recurse $tmp -Filter 'syncthing.exe' | Select-Object -First 1
    if (-not $exe) { throw 'syncthing.exe not found in zip' }
    Copy-Item $exe.FullName (Join-Path $dest 'syncthing.exe') -Force
    Write-Host "Bundled: $(Join-Path $dest 'syncthing.exe')"
}
