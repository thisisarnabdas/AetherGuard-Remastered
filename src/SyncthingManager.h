#pragma once

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QProcess>
#include <QVariantList>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace ag {

// Manages a *bundled* Syncthing daemon used solely to replicate the
// (already encrypted) vault file between the user's own devices.
//
// Privacy posture:
//  * GUI/API bound to 127.0.0.1 on a random port, random API key.
//  * Global discovery and relays are ENABLED (stock Syncthing defaults)
//    so pairing is seamless from anywhere: devices find each other via
//    the public discovery servers / encrypted relays, which only ever
//    see device IDs and ciphertext. Crash reporting and auto-upgrade
//    stay disabled; the binary is never replaced under the running app.
//  * Syncthing only ever sees the encrypted .agvault file.
//
// Instance isolation (hard requirement): AetherGuard's Syncthing is a
// completely independent instance from any system Syncthing — its own
// bundled binary, its own private home/config/keys inside the app-data
// folder, its own GUI and listen ports, and the ONLY folder it ever
// shares is the vault folder, only with other AetherGuard devices.
// The system instance's config, folders and devices are never read or
// modified, and the two can run side by side on the same machine.
//
// The binary is looked up next to the executable (bundled layout
// produced by the packaging scripts), or via the
// AETHERGUARD_SYNCTHING_PATH environment variable. There is deliberately
// no PATH fallback to a system syncthing. If none is found the manager
// reports `available=false` and the vault works fully offline.
//
// On Android the binary ships as libsyncthing.so inside the APK's native
// library directory (a static Go executable; see scripts/fetch-syncthing)
// and is executed from there. If the platform refuses that exec, it is
// copied into app-private storage and retried from there.
class SyncthingManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool syncEnabled READ syncEnabled WRITE setSyncEnabled NOTIFY syncEnabledChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString syncthingVersion READ syncthingVersion NOTIFY syncthingVersionChanged)
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY deviceIdChanged)
    Q_PROPERTY(QString binaryPath READ binaryPath CONSTANT)
    Q_PROPERTY(QString folderPath READ folderPath NOTIFY folderPathChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList pendingFolders READ pendingFolders NOTIFY pendingFoldersChanged)

public:
    explicit SyncthingManager(QObject *parent = nullptr);
    ~SyncthingManager() override;

    bool available() const { return !m_binaryPath.isEmpty(); }
    bool running() const { return m_running; }
    bool busy() const { return m_busy; }
    bool syncEnabled() const { return m_syncEnabled; }
    void setSyncEnabled(bool enabled);
    QString statusText() const { return m_statusText; }
    QString syncthingVersion() const { return m_syncthingVersion; }
    QString deviceId() const { return m_deviceId; }
    QString binaryPath() const { return m_binaryPath; }
    QString folderPath() const { return m_folderPath; }
    QVariantList devices() const { return m_devices; }
    QVariantList pendingFolders() const { return m_pendingFolders; }

    QString homeDir() const;

    Q_INVOKABLE void startService();
    Q_INVOKABLE void stopService();
    // Points Syncthing at the folder containing the vault file and makes
    // sure the shared "aetherguard-vault" folder exists there.
    Q_INVOKABLE void setVaultDirectory(const QString &dir);
    Q_INVOKABLE void scanNow();
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void addDevice(const QString &deviceId, const QString &name);
    Q_INVOKABLE void removeDevice(const QString &deviceId);
    Q_INVOKABLE void acceptPendingFolder(const QString &folderId,
                                         const QString &deviceId);
    Q_INVOKABLE void copyDeviceId();

signals:
    void availableChanged();
    void runningChanged();
    void busyChanged();
    void syncEnabledChanged();
    void statusTextChanged();
    void syncthingVersionChanged();
    void deviceIdChanged();
    void folderPathChanged();
    void devicesChanged();
    void pendingFoldersChanged();

private:
    void setRunning(bool r);
    void setBusy(bool b);
    void setStatus(const QString &s);
    // If a previous AetherGuard instance left our (isolated) daemon
    // running — e.g. the app was force-killed — adopt it instead of
    // spawning a second one that dies on the home lock file. Adoption is
    // verified against OUR gui port + API key only, so a system Syncthing
    // instance can never be mistaken for ours. `then` runs on failure.
    void tryAdoptExisting(std::function<void()> then);
    void killAdoptedByLockPid();
    bool tryCopyFallbackForExec(); // Android: copy binary to app storage + chmod
    QString findBinary() const;
    QString configPath() const;
    bool ensureGeneratedConfig(); // runs `syncthing generate` (blocking, short)
    bool patchConfigXml();        // hardening + gui address/api key + folder
    void launchProcess();
    void afterStarted();
    int pickFreePort() const;
    QString apiKey();

    using JsonCallback = std::function<void(bool ok, const QJsonDocument &doc,
                                            const QString &error)>;
    void restRequest(const QString &method, const QString &path,
                     const QJsonObject &body, JsonCallback callback);
    void restRequest(const QString &method, const QString &path,
                     JsonCallback callback)
    {
        restRequest(method, path, QJsonObject{}, std::move(callback));
    }
    void pollStatus();
    void pollPending();
    void ensureFolderViaRest();

    QString m_binaryPath;
    QString m_folderPath;
    QString m_deviceId;
    QString m_statusText;
    QString m_syncthingVersion;
    QVariantList m_devices;
    QVariantList m_pendingFolders;
    bool m_syncEnabled = true;
    bool m_running = false;
    bool m_busy = false;
    bool m_stopping = false;
    bool m_adopted = false; // daemon was already running; we didn't spawn it
    bool m_triedCopyFallback = false; // Android exec fallback already attempted
    int m_guiPort = 0;

    QProcess m_process;
    QNetworkAccessManager *m_nam = nullptr;
    QTimer *m_pollTimer = nullptr;
    QFile *m_logFile = nullptr;
};

} // namespace ag
