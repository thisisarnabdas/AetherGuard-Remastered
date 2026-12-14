# AetherGuard on Android

AetherGuard ships for Android from the same codebase as the desktop app:
C++20 + Qt 6.8+ (QML UI, no Widgets), Botan 3 crypto, the identical
`.agvault` format and the identical built-in sync engine. Nothing is
reimplemented — the port is the platform adaptations described here.

## Feature mapping (desktop → Android)

| Desktop feature | Android |
| --- | --- |
| Create/open vault at a typed/picked path | Vault lives in **app-private storage** (`vault.agvault` in the app's internal data dir). Creating needs no path. Opening an existing vault: pick it with the system file picker (SAF) on the lock screen — a copy is imported into private storage and unlocked. Moving a vault on/off the phone is done with the file manager / any file-transfer tool, then picked on the other side. |
| Entries, groups, favourites, tags, search, sort, expiry, notes | Same screens; on narrow screens (< 720px) the three-pane layout collapses to one pane at a time (list → detail/editor), group sidebar becomes filter chips, and **Back** unwinds detail → list. |
| Attachments (encrypted in vault) | Same. The picker returns `content://` URIs, read through a small `ContentResolver` JNI bridge (`AndroidFiles.java`). Saving an attachment writes back through the picked document. |
| Plaintext CSV export | Same, via SAF save dialog. |
| Password generator, strength meter | Same C++ code (Botan `System_RNG` → Android `getrandom`). |
| Live TOTP codes | Same. |
| Copy secret + clipboard auto-clear | Same, with the Android 13+ **sensitive clipboard** flag so secrets never appear in clipboard previews. |
| Open entry URL in browser | `QDesktopServices` → system browser, unchanged. |
| Auto-lock after inactivity | Same setting, plus: leaving the app stamps the time and flushes pending saves; returning after the configured interval locks the vault (Android may freeze timers while backgrounded, so the check runs on resume). |
| Tray icon + "minimise to tray" | Not applicable on Android (no tray concept). Lock is always one tap away (header **Lock**, or close the app). |
| `Ctrl+L/N/F` shortcuts | Replaced by the on-screen Lock button, the `+` button and the search field. Desktop shortcuts still work on desktop. |
| Built-in sync (LAN beacons, global discovery, relays) | Same engine, same pairing by Device ID. It runs **while the app is in the foreground** — Android suspends background processes, so background syncing pauses until you reopen AetherGuard (catch-up happens automatically on reopen). Permissions: `INTERNET`, `ACCESS_NETWORK_STATE`, `ACCESS_WIFI_STATE`, `CHANGE_WIFI_MULTICAST_STATE` (all install-time, no prompts). |
| Single-instance lock file, CLI args | Not used on Android (one activity instance; vaults are picked in-app). |
| Windows/Linux installers | APKs (`arm64-v8a` for phones, `x86_64` for emulators) from the GitHub Release. Debug-signed in CI (sideloadable); sign with your own keystore for distribution (below). |

Storage-related guarantees carry over unchanged:

- The vault file is only ever written atomically (temp file + rename in
  private storage), so a killed process can never leave a half-written vault.
- `android:allowBackup="false"` plus backup-exclusion rules keep the vault
  and settings out of cloud backups and device-transfer archives.
- No legacy storage permissions (`WRITE_EXTERNAL_STORAGE` etc.) are
  requested or needed, and no deprecated Qt/Botan APIs are used.

## Cross-platform sync compatibility

Sync is the same code on every platform, and the wire/storage formats
are platform-independent by construction:

- **Vault file**: big-endian binary format, KDF parameters in the
  header, zlib-compressed payload — a vault written on any platform
  opens on all of them (guarded by the `vaultFixtureOpens` regression
  test against a committed desktop-written fixture).
- **Device ID**: SHA-256 of the peer certificate DER → Base32 with Luhn
  check digits. The certificate is generated per-install with Botan
  (ECDSA P-256, standard X.509/PKCS#8), so pairing by ID works in any
  direction (phone↔desktop, phone↔phone).
- **Wire protocol**: all multi-byte integers are written big-endian by
  hand; frames carry the raw encrypted vault bytes; index exchange is
  `(sha256, size, mtime)` with newest-wins/conflict-copy semantics
  (`decideSync`, unit-tested). The Syncthing discovery/relay framing is
  the published big-endian relay-v1/globaldisco-v3 protocol.
- **TLS**: `QSslSocket`/`QSslServer` with pinned peer certificates on
  all platforms. The Qt Android package does **not** bundle OpenSSL
  libraries, so CMake pulls them in via KDAB `android_openssl`
  (FetchContent — first Android configure needs network) exactly as the
  Qt 6.12 Android OpenSSL docs prescribe; `VaultSyncEngine` also checks
  `QSslSocket::supportsSsl()` and reports clearly if no backend exists.
- **Platform differences** are confined to presentation: Android adds
  the `CHANGE_WIFI_MULTICAST_STATE`/`ACCESS_WIFI_STATE` permissions for
  LAN beacons and an `Android device` fallback name, and sync pauses
  while Android suspends the backgrounded app (it catches up on reopen).

## Deprecated-API posture (Qt 6.12 / Botan 3, desktop + Android)

Verified against the installed Qt 6.12 and Botan 3.14 headers and by
building with `-DQT_DISABLE_DEPRECATED_BEFORE=0x060800
-Wdeprecated-declarations` (zero warnings):

- Qt: only current APIs are used (`QSslSocket::setActiveBackend` and
  `QQuickWindow::grabWindow` are the current Qt 6 replacements, not
  deprecated; `QSslServer`, `QtQuick.Dialogs` on Android SAF,
  `QJniObject` public API — no `QtAndroidPrivate`/core-private headers,
  no `QAndroidJniObject`, no `Qt.labs.platform` dialogs). The unused
  `QtXml` dependency was dropped; Widgets is desktop-tray-only.
- Botan: only public, non-deprecated entry points (`PasswordHashFamily`
  for Argon2id instead of the soon-internal `argon2.h`, `system_rng()`,
  `EC_Group::from_name`, `AEAD_Mode::create_or_throw`, a local PEM
  writer instead of the soon-internal `pem.h`). No deprecated modules
  (md5/rc4/dsa/…) are linked.
- CI: first-party actions are on Node 24 runtimes (`checkout@v5`,
  `upload-artifact@v6`, `download-artifact@v7`, `setup-java@v5`);
  the SDK/NDK is installed with `sdkmanager` directly.
- Java/Android: `ContentResolver`-based SAF access (no legacy storage
  permissions), `dataExtractionRules` for API 31+ alongside the
  pre-31 backup rules.

## Building

### Prerequisites

- **Qt 6.8+** with Android kits installed (Qt Online Installer:
  `Android arm64-v8a` and/or `Android x86_64`)
- **Android SDK + NDK r26+**, **JDK 17** (`JAVA_HOME`)
- **CMake + Ninja**
- **Botan 3 for Android**, per ABI. Easiest via vcpkg:

  ```bash
  vcpkg install botan:arm64-android --triplet arm64-android
  vcpkg install botan:x86_64-android --triplet x86_64-android
  ```

  Or build Botan from source with the NDK clang (see the
  [Botan handbook](https://botan.randombit.net/handbook/building.html)):

  ```bash
  export NDK=$ANDROID_NDK_ROOT
  export CXX=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android26-clang++
  export AR=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ar
  ./configure.py --os=android --cc=clang --cpu=arm64 --disable-shared --prefix=$PWD/../botan-arm64
  make -j && make install   # then -DBotan_DIR=$PWD/../botan-arm64/lib/cmake/Botan-3.x
  ```

  (Use `x86_64-linux-android26-clang++` and `--cpu=x86_64` for the emulator ABI.)

- **Network on first configure**: CMake fetches KDAB `android_openssl`
  (the OpenSSL libraries `QSslSocket` needs on Android — the Qt package
  doesn't bundle them; see "Cross-platform sync compatibility" above).

### Build the APK

Windows (PowerShell):

```powershell
scripts\build-android.ps1                                  # arm64-v8a
scripts\build-android.ps1 -Abi x86_64                      # emulator image
scripts\build-android.ps1 -QtDir C:\Qt\6.12.0\android_arm64_v8a -BotanDir <botan-cmake-dir>
```

Linux/macOS:

```bash
export QT_ANDROID_DIR=~/Qt/6.12.0/android_arm64_v8a
export ANDROID_NDK_ROOT=/path/to/ndk/26.x
bash scripts/build-android.sh --abi arm64-v8a
bash scripts/build-android.sh --abi x86_64    # emulator
```

Output: `build-android/<abi>/AetherGuard.apk` — install with
`adb install -r build-android/arm64-v8a/AetherGuard.apk`.

One build directory per ABI; CMake picks the ABI from
`-DANDROID_ABI` (set by the scripts from the NDK toolchain file).

### Signing releases

Set these environment variables before building and `androiddeployqt`
signs with your keystore instead of a generated debug key:

```bash
export QT_ANDROID_KEYSTORE_PATH=/path/to/release.keystore
export QT_ANDROID_KEYSTORE_ALIAS=my-alias
export QT_ANDROID_KEYSTORE_PASSCODE=your-password
```

### CI

`.github/workflows/release.yml` builds both APKs on every push/PR
(Qt Android kit via `install-qt-action`, Botan via vcpkg, NDK 26) and
publishes them on the rolling release next to the Windows/Linux assets.

## On-device checklist

1. Install the APK, create a vault (private storage), add an entry with
   TOTP + attachment (pick a file from Downloads).
2. Copy the password — clipboard preview must stay blurred; paste in
   another app before the auto-clear interval expires.
3. Background the app for longer than the auto-lock interval; reopen → vault locked.
4. Pair with a desktop install by Device ID (sync panel) and confirm the
   vault replicates; turn on airplane mode → LAN/internet sync pauses, resumes after.
5. Export CSV via the save picker; save an attachment back out.
6. Rotate the phone (portrait/landscape) and use Back: list ↔ detail ↔ editor must stay sane.
