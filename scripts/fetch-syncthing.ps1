# Downloads the latest Syncthing release for this platform into
# bundled-syncthing/ so CMake bundles it next to AetherGuard.
# Requires network access. Usage:  pwsh scripts\fetch-syncthing.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dest = Join-Path $root 'bundled-syncthing'
New-Item -ItemType Directory -Force $dest | Out-Null

$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'amd64' }
$rel = Invoke-RestMethod 'https://api.github.com/repos/syncthing/syncthing/releases/latest'
$asset = $rel.assets | Where-Object { $_.name -match "windows-$arch.*\.zip$" } | Select-Object -First 1
if (-not $asset) { throw "No windows-$arch asset in release $($rel.tag_name)" }
Write-Host "Syncthing $($rel.tag_name) — $($asset.name)"
$zip = Join-Path $env:TEMP $asset.name
Invoke-WebRequest $asset.browser_download_url -OutFile $zip
$tmp = Join-Path $env:TEMP ("syncthing-" + $rel.tag_name)
Expand-Archive $zip -DestinationPath $tmp -Force
$exe = Get-ChildItem -Recurse $tmp -Filter 'syncthing.exe' | Select-Object -First 1
Copy-Item $exe.FullName (Join-Path $dest 'syncthing.exe') -Force
Write-Host "Bundled: $(Join-Path $dest 'syncthing.exe')"
