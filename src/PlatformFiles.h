#pragma once

// Platform file/clipboard bridge.
//
// Desktop file pickers return file:// URLs that QFile can open directly.
// Android's Storage Access Framework (SAF, used by QtQuick.Dialogs since
// Qt 6.6) returns content:// URIs instead: they are not filesystem paths
// and must go through ContentResolver (see android/src/.../AndroidFiles.java).
// These helpers hide that split so VaultManager can stay path-based where
// it already is and URL-based where the picker is involved. No legacy
// external-storage permission is used anywhere.

#include <QByteArray>
#include <QString>
#include <QUrl>

namespace ag::platform {

// Reads a whole file from a local or content:// URL.
bool readFileFromUrl(const QUrl &url, QByteArray &out, QString *error = nullptr);

// Writes (truncating) a whole file to a local or content:// URL.
bool writeFileToUrl(const QUrl &url, const QByteArray &data, QString *error = nullptr);

// Best-effort human-readable file name for picker URLs (DISPLAY_NAME on
// Android, last path component elsewhere). May be empty.
QString displayNameForUrl(const QUrl &url);

// Returns a real local path for a URL: the path itself for local URLs;
// for content:// URLs the content is copied into the app-private imports
// directory and that copy's path is returned (the vault then lives in
// app-private storage, which is also what makes atomic temp+rename saves
// and the sync engine work unchanged on Android). Empty on failure.
QString localPathForUrl(const QUrl &url, QString *error = nullptr);

// Android 13+ sensitive-clipboard marking (hides the clipboard preview).
// Returns false where unsupported; callers fall back to QClipboard.
bool setSensitiveClipboardText(const QString &text);

// Android: true when the app may write to shared storage directly
// (All Files Access on API 30+, legacy write permission below).
// Always true on other platforms.
bool hasAllFilesAccess();

// Android: opens the All Files Access settings screen (API 30+) or the
// legacy runtime-permission dialog. No-op elsewhere.
void requestAllFilesAccess();

} // namespace ag::platform
