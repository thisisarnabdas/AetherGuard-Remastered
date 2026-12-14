#pragma once

#include "EntryModel.h"
#include "Vault.h"

#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <functional>

class QClipboard;

namespace ag {

// Application-facing vault controller exposed to QML.
//
// Responsibilities:
//  * create/open/lock a vault (Argon2id runs on a worker thread),
//  * entry & group CRUD with debounced atomic saves,
//  * clipboard copy with timed auto-clear (only clears *our* content),
//  * inactivity auto-lock,
//  * detecting vault changes delivered by Syncthing/another device and
//    reloading safely (never silently discards unsaved editor state:
//    the editor is always saved or cancelled before a reload is applied
//    when the user confirms, see `externalChangePending`).
class VaultManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY unlockedChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString vaultPath READ vaultPath NOTIFY vaultPathChanged)
    Q_PROPERTY(QString vaultName READ vaultName NOTIFY vaultPathChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(int entryCount READ entryCount NOTIFY entriesChanged)
    Q_PROPERTY(bool externalChangePending READ externalChangePending
                   NOTIFY externalChangePendingChanged)
    Q_PROPERTY(EntryModel *entriesModel READ entriesModel CONSTANT)
    Q_PROPERTY(GroupModel *groupsModel READ groupsModel CONSTANT)
    // Settings (persisted in QSettings, never alongside secrets)
    Q_PROPERTY(int autoLockMinutes READ autoLockMinutes WRITE setAutoLockMinutes
                   NOTIFY settingsChanged)
    Q_PROPERTY(int clipboardClearSeconds READ clipboardClearSeconds
                   WRITE setClipboardClearSeconds NOTIFY settingsChanged)
    Q_PROPERTY(bool animationsEnabled READ animationsEnabled
                   WRITE setAnimationsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool minimizeToTray READ minimizeToTray WRITE setMinimizeToTray
                   NOTIFY settingsChanged)
    // Android: the default vault always lives in
    // Documents/AetherGuardSync/ (shared storage, so external sync
    // tools can reach it; needs All Files Access). Other vaults are
    // imported through the system file picker (see localPathForUrl).
    Q_PROPERTY(QString defaultVaultPath READ defaultVaultPath CONSTANT)
    Q_PROPERTY(bool isAndroid READ isAndroid CONSTANT)
    // Android: may the app write to shared storage (Documents/…)?
    // Always true on desktop. Refreshed on app resume.
    Q_PROPERTY(bool allFilesAccess READ hasAllFilesAccess NOTIFY allFilesAccessChanged)

public:
    explicit VaultManager(QObject *parent = nullptr);
    ~VaultManager() override;

    bool unlocked() const { return m_unlocked; }
    bool busy() const { return m_busy; }
    QString vaultPath() const { return m_vaultPath; }
    QString vaultName() const
    {
        return m_vaultPath.isEmpty()
            ? QString()
            : QFileInfo(m_vaultPath).completeBaseName();
    }
    QString errorMessage() const { return m_error; }
    QString statusMessage() const { return m_status; }
    int entryCount() const { return m_unlocked ? m_data.entries.size() : 0; }
    bool externalChangePending() const { return m_externalChange; }
    EntryModel *entriesModel() { return &m_entryModel; }
    GroupModel *groupsModel() { return &m_groupModel; }

    int autoLockMinutes() const { return m_autoLockMinutes; }
    void setAutoLockMinutes(int v);
    int clipboardClearSeconds() const { return m_clipboardClearSeconds; }
    void setClipboardClearSeconds(int v);
    bool animationsEnabled() const { return m_animations; }
    void setAnimationsEnabled(bool v);
    bool minimizeToTray() const { return m_minimizeToTray; }
    void setMinimizeToTray(bool v);

    QString defaultVaultPath() const;
    bool hasAllFilesAccess() const;
    Q_INVOKABLE void requestAllFilesAccess();
    bool isAndroid() const
    {
#if defined(Q_OS_ANDROID)
        return true;
#else
        return false;
#endif
    }

    // --- Vault lifecycle ----------------------------------------------------
    Q_INVOKABLE void createVault(const QString &path, const QString &password);
    Q_INVOKABLE void openVault(const QString &path, const QString &password);
    Q_INVOKABLE void lock();
    Q_INVOKABLE void changeMasterPassword(const QString &oldPassword,
                                          const QString &newPassword);
    Q_INVOKABLE void reloadFromDisk(); // after accepting an external change
    Q_INVOKABLE void flushSave();      // immediate save (quit/lock)

    // --- Entries -------------------------------------------------------------
    // `fields` keys: title, username, password, url, notes, totpSecret,
    //                groupId, tags (list or comma string), favorite,
    //                expiresAt (ISO string or empty)
    Q_INVOKABLE QString addEntry(const QVariantMap &fields);
    Q_INVOKABLE bool updateEntry(const QString &id, const QVariantMap &fields);
    Q_INVOKABLE bool deleteEntry(const QString &id);
    Q_INVOKABLE QString duplicateEntry(const QString &id);
    // Full snapshot for the editor/detail pane. Password included only when
    // revealPassword=true (transient QString at the QML boundary).
    Q_INVOKABLE QVariantMap entryData(const QString &id, bool revealPassword);
    Q_INVOKABLE QString revealPassword(const QString &id);

    // --- Clipboard / external -------------------------------------------------
    // Generic copy with the same timed auto-clear (e.g. generated passwords).
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE bool copyUsername(const QString &id);
    Q_INVOKABLE bool copyPassword(const QString &id);
    Q_INVOKABLE bool copyTotp(const QString &id);
    Q_INVOKABLE bool openEntryUrl(const QString &id);

    // --- Groups ---------------------------------------------------------------
    Q_INVOKABLE QString addGroup(const QString &name);
    Q_INVOKABLE bool renameGroup(const QString &id, const QString &name);
    Q_INVOKABLE bool deleteGroup(const QString &id);

    // --- Attachments ------------------------------------------------------------
    Q_INVOKABLE QVariantList attachmentsOf(const QString &id);
    Q_INVOKABLE bool addAttachment(const QString &id, const QUrl &fileUrl);
    Q_INVOKABLE bool removeAttachment(const QString &id, int index);
    Q_INVOKABLE bool saveAttachmentAs(const QString &id, int index, const QUrl &fileUrl);

    // --- Password tools ---------------------------------------------------------
    Q_INVOKABLE QString generatePassword(int length, bool upper, bool lower,
                                         bool digits, bool symbols,
                                         bool excludeAmbiguous);
    Q_INVOKABLE QVariantMap passwordStrength(const QString &password);

    // --- TOTP -------------------------------------------------------------------
    Q_INVOKABLE QString totpCode(const QString &secretOrUrl);
    Q_INVOKABLE int totpSecondsRemaining(const QString &secretOrUrl);
    Q_INVOKABLE bool isValidTotpSecret(const QString &secretOrUrl);

    // --- Export -------------------------------------------------------------------
    // Plaintext CSV export — QML must confirm with the user first.
    Q_INVOKABLE bool exportCsv(const QUrl &fileUrl);
    // Writes an encrypted copy of the current vault file to a picked
    // destination (local path or Android SAF content:// URI) — for
    // backup/transfer, including Android builds where the live vault
    // sits in app-private storage other apps cannot read.
    Q_INVOKABLE bool exportVaultCopy(const QUrl &fileUrl);

    // --- Recent vaults (paths only) ---------------------------------------------
    Q_INVOKABLE QStringList recentVaults();
    Q_INVOKABLE QString lastVaultPath();
    Q_INVOKABLE bool fileExists(const QString &path);
    // Resolves a picker URL (file:// on desktop, content:// via the
    // Android Storage Access Framework) to a real local path. On Android
    // content:// files are copied into app-private storage — this is how
    // an existing .agvault picked from Downloads becomes openable, and
    // how attachments/exports pick their targets.
    Q_INVOKABLE QString localPathForUrl(const QUrl &url);

    // Called by main.cpp/activity filter.
    void pokeIdleTimer();

signals:
    void unlockedChanged();
    void busyChanged();
    void vaultPathChanged();
    void errorMessageChanged();
    void statusMessageChanged();
    void entriesChanged();
    void externalChangePendingChanged();
    void settingsChanged();
    void allFilesAccessChanged();
    void vaultFileChangedExternally(); // QML may warn before reloadFromDisk()
    void vaultSaved(const QString &path);
    void lockRequested(); // tray / shortcut -> hide window etc. handled in main

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class Op { None, Create, Open, ChangePassword, Reload };

    void setBusy(bool b);
    void setError(const QString &msg);
    void setStatus(const QString &msg);
    void applyOpened(OpenedVault &&opened, const QString &path,
                     SecureBytes masterPassword);
    void finishWithError(const QString &msg);
    void startAsync(Op op, std::function<OpenedVault()> work,
                    SecureBytes pendingPassword = {});
    int indexOfEntry(const QUuid &id) const;
    Entry *entryById(const QUuid &id);
    void applyFields(Entry &e, const QVariantMap &fields, bool isNew);
    void markDirty();
    bool saveNow();
    void installWatcher();
    void handleExternalFileChange();
    void copySensitive(const QString &text);
    void clearClipboardIfOurs();
    void rememberRecentVault(const QString &path);
    void resetIdleTimer();

    VaultData m_data;
    SecureBytes m_vaultKey;
    SecureBytes m_masterPassword; // retained while unlocked for remote reloads
    VaultHeader m_header;
    QString m_vaultPath;
    bool m_unlocked = false;
    bool m_busy = false;
    bool m_externalChange = false;
    bool m_dirty = false; // in-memory data differs from the file on disk
    QString m_error;
    QString m_status;

    EntryModel m_entryModel;
    GroupModel m_groupModel;

    QTimer m_saveTimer;       // debounce writes (250 ms)
    QTimer m_idleTimer;       // auto-lock
    QTimer m_clipboardTimer;  // clipboard auto-clear
    QTimer m_externalTimer;   // debounce watcher events
    QFileSystemWatcher m_watcher;
    QByteArray m_lastFileHash; // fingerprint of the file as last written/read
    QString m_clipboardValue;  // scrubbed on clear/lock

    QFutureWatcher<OpenedVault> *m_watcherFuture = nullptr;
    Op m_pendingOp = Op::None;
    SecureBytes m_pendingPassword;
    QString m_pendingPath;

    int m_autoLockMinutes = 5;
    int m_clipboardClearSeconds = 15;
    bool m_animations = true;
    bool m_minimizeToTray = false;
    QDateTime m_inactiveSince; // Android: when the app left the foreground
};

} // namespace ag
