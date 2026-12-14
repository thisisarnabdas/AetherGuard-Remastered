<div align="center">

# 🛡️ AetherGuard **Remastered**

### Your passwords, kept only on your devices. 🔒

[![License: GPL v3](https://img.shields.io/badge/License-GPL%20v3-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Windows%20%7C%20Linux%20%7C%20Android-7F52FF)](https://github.com/thisisarnabdas/AetherGuard-Remastered)
[![Qt](https://img.shields.io/badge/Qt-6.12-41CD52)](https://www.qt.io/)
[![Crypto](https://img.shields.io/badge/Argon2id%20%2B%20AES--256--GCM-FF6B6B)](https://botan.randombit.net/)
[![No telemetry](https://img.shields.io/badge/Telemetry-None-success)](https://github.com/thisisarnabdas/AetherGuard-Remastered)
[![100% local](https://img.shields.io/badge/Cloud-None-important)](#)

**A complete from-scratch remake of [AetherGuard](https://github.com/thisisarnabdas/AetherGuard)** —
same promise (your digital fortress, no sketchy cloud), rebuilt in modern **C++ + Qt QML**
to be faster, safer, and genuinely beautiful. ✨

[Features](#-features) · [Screenshots](#-screenshots) · [Get it running](#-get-it-running) · [Sync your devices](#-sync-between-your-devices) · [Security in plain English](#-security-in-plain-english) · [FAQ](#-faq)

</div>

---

## 📸 Screenshots

<div align="center">
  <img src="docs/screenshots/lock-screen.png" width="47%" alt="AetherGuard lock screen">
  <img src="docs/screenshots/vault.png" width="47%" alt="AetherGuard vault">
</div>

> 🔐 *One master password unlocks everything. Your vault is a single encrypted file on **your** disk — copy it, back it up, or sync it between your devices. No account, no server, no one to call when it leaks (it can't — there's nothing to leak).*

---

## ✨ Features

### 🔐 Your vault, your rules
- 🗂️ **Groups, favourites & tags** — organize logins like you think about them
- 📎 **Attachments** — recovery codes, scans, anything — stored **encrypted inside the vault**
- 🔍 **Instant search** across titles, usernames, URLs and tags
- ⏰ **Expiry dates** so you know what to rotate before it bites you
- 📝 **Notes** for every entry

### 🔑 Passwords that fight back
- 🎲 **Built-in generator** using your computer's secure random source (not your browser's `Math.random`), with length + character controls and a live strength meter
- 🛡️ **Strength checker** that warns you about weak/reused-feeling passwords
- 📋 **Copy with auto-clear** — copied secrets wipe themselves from the clipboard after a few seconds (only *our* copies — your own clipboard is never touched)
- 👁️ **Reveal on demand** — passwords stay masked until you explicitly peek

### 📱 Two-factor codes, built in
- ⏱️ **Live TOTP codes** (the 6-digit codes from your authenticator app) with countdown bar — paste a Base32 secret or an `otpauth://` link and you're done

### 🔄 Sync — without the cloud
- 📡 **No built-in sync** — the vault is a single encrypted file with no daemon attached; replicate it with your own [Syncthing](https://syncthing.net) installation if you want multi-device access
- 💾 **Atomic saves + external-change reload** — the vault file is never half-written, even if your laptop dies mid-save; when an external sync delivers a newer copy, AetherGuard notices and offers a one-click reload instead of silently overwriting anything

### ⚙️ Polish
- 🎨 Animated dark-violet interface (toggle animations off if you like it snappy-still)
- ⌨️ Shortcuts: `Ctrl+L` lock · `Ctrl+N` new entry · `Ctrl+F` search
- 🔒 **Auto-lock** after inactivity, optional tray icon with quick-lock
- 🪟 **Windows + Linux + Android** — same Qt/QML app, touch layout on phones (see [docs/android.md](docs/android.md)), Wayland-native on Linux
- 🆓 **Free & open source (GPL-3.0)** — audit every line

---

## 🚀 Get it running

### 🪟 Windows (easiest)
1. Download **`AetherGuard-1.0.0-windows-x64.exe`** (installer) from the [Releases page](https://github.com/thisisarnabdas/AetherGuard-Remastered/releases) — or the portable `.zip` if you like things uninstalled.
2. Run it, choose **Create new**, pick where the vault file lives (`vault.agvault`), set a strong master password.
3. Add your first entry with `Ctrl+N`. Done. 🎉

> ⚠️ **There is no password recovery, by design.** Pick a long passphrase (four random words works great) and keep a backup of the vault file somewhere safe. Anyone with the file *and* the password can open it — nobody else can.

### 🐧 Linux
Grab **`AetherGuard-<version>-x86_64.AppImage`** from [Releases](https://github.com/thisisarnabdas/AetherGuard-Remastered/releases), make it executable, run it. Built with the [Anylinux-AppImages](https://github.com/pkgforge-dev/Anylinux-AppImages) system (sharun) — every library bundled, works on any distro (glibc or musl), Wayland included. 🐧✨

### 🤖 Android
Grab **`AetherGuard-<version>-android-arm64-v8a.apk`** from [Releases](https://github.com/thisisarnabdas/AetherGuard-Remastered/releases) and sideload it. Your vault lives in `Documents/AetherGuardSync/` (grant All files access on first launch); pick an existing `.agvault` on the lock screen to import it there. Full details + source build instructions: [docs/android.md](docs/android.md). 📱

### Building from source (nerds corner 🤓)

**Windows** (MSYS2 UCRT64 shell):
```bash
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-qt6 \
          mingw-w64-ucrt-x86_64-qt6-declarative mingw-w64-ucrt-x86_64-libbotan \
          mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja \
          mingw-w64-ucrt-x86_64-nsis
./scripts/build-windows.ps1     # -> installer .exe + portable .zip
```

**Linux** (AppImage, via [Anylinux-AppImages](https://github.com/pkgforge-dev/Anylinux-AppImages)/sharun):
CI builds it in an Arch container — locally you need Arch (or the
`ghcr.io/pkgforge-dev/archlinux` container) with the
[pkgforge setup](https://github.com/pkgforge-dev/Anylinux-AppImages/blob/main/HOW-TO-MAKE-THESE.md):
```bash
./get-dependencies.sh   # pacman deps + debloated libs + cmake build into /usr
./make-appimage.sh      # quick-sharun bundles the app -> dist/*.AppImage
```
**Android** (Qt Android kit + NDK r26+ + JDK 17 + Botan for Android via vcpkg):
```bash
vcpkg install botan:arm64-android --triplet arm64-android
./scripts/build-android.ps1    # Windows  -> build-android/arm64-v8a/AetherGuard.apk
bash scripts/build-android.sh --abi arm64-v8a   # Linux/macOS
```
Or simply trigger the **Release (Windows + Linux + Android)** GitHub Actions workflow.

**Tests:** `ctest --test-dir build --output-on-failure` — crypto, tamper-detection, TOTP vectors, vault lifecycle (incl. cross-platform vault fixture and tags regression).

---

## 🔄 Sync between your devices

There is none built in — by design. The vault is one encrypted file;
replicate it between devices with your own [Syncthing](https://syncthing.net)
installation (share the folder containing it). On Android the vault always
lives in `Documents/AetherGuardSync/` — grant the one-time **All files
access** prompt on first launch and your Syncthing can sync that folder
directly, no export step needed. When a newer copy of the vault file arrives,
AetherGuard shows a **Reload** banner. That's all — no daemon, no accounts,
no network traffic from the app itself.

---

## 🔐 Security in plain English

- **Your master password never leaves your machine** and is never stored. It unlocks a random key that encrypts the vault with **AES-256-GCM** (the same class of cipher banks and Signal use), itself protected by **Argon2id** — a deliberately slow, memory-hard KDF that makes brute-forcing painful.
- **Tamper-evident:** change even one byte of the vault file and it refuses to open.
- **No telemetry, no analytics, no accounts, no phone-home.** AetherGuard itself makes no network connections at all — sync (if you want it) is your own Syncthing's business, configured by you.
- **Secrets in memory are wiped** when you lock, core dumps are disabled, and nothing sensitive is ever written to logs.
- The original Python AetherGuard encrypted entries with a **hard-coded AES key committed to GitHub** — treat any password ever stored in the old app as compromised and rotate it. The Remastered vault format is incompatible on purpose. 🧹

---

## ❓ FAQ

**Is my data really only on my devices?**
Yes. One encrypted file. Back it up like any important file (two copies, different places). Sync is optional: replicate the file with your own Syncthing installation (see the Sync section) — AetherGuard itself has no sync service.

**What if I forget my master password?**
It's gone — that's the price of nobody (including us) being able to reset it for you. Choose a memorable passphrase and store a recovery copy of the vault file somewhere safe.

**Can I use it on phone?**
Yes — the Android APK is the same Qt/QML app: same vault format, same (absence of) sync, touch layout, system file picker for importing/exporting vaults and attachments, and the vault always in `Documents/AetherGuardSync/` so your own Syncthing can sync it. See [docs/android.md](docs/android.md) for the details.

**I already have Syncthing/SyncTrayzor installed. Will they conflict?**
No conflict at all: AetherGuard has no sync daemon and doesn't touch Syncthing in any way. Just use your existing Syncthing to sync the vault folder (see the Sync section) — that's the recommended setup.

**Why Wayland-native but no auto-type/global hotkeys?**
Wayland deliberately forbids synthetic keystrokes and global shortcuts for security — so we don't fake them with XWayland hacks. Copy/paste + `Ctrl+L/N/F` cover the workflow natively.

**Is this affiliated with KeePassXC?**
No — but it's inspired by the same philosophy (local encrypted vault, groups, TOTP, attachments), rebuilt as a fast QML app. KeePassXC and .kdbx files are not compatible with `.agvault`.

---

## 🙏 Credits & license

- **Original AetherGuard** by [Arnab Das](https://github.com/thisisarnabdas) — the Flask/Python app this is a from-scratch remake of.
- **Remastered** — modern C++ (Qt 6.12, QML), crypto by [Botan 3](https://botan.randombit.net/) (BSD-2), no sync service of its own (replicate the vault file with your own [Syncthing](https://syncthing.net) if desired).
- License: **GPL-3.0** — see [LICENSE](LICENSE) / `assets/LICENSE.txt`. Fork it, audit it, ship it. Just keep it open. 👐

<div align="center">

### 🛡️ AetherGuard Remastered — *your impenetrable digital fortress, rebuilt.* 🏰

⭐ Star it if it keeps your passwords better than a sticky note. 📌

</div>
