#include "VaultManager.h"

#include "PasswordGenerator.h"
#include "PlatformFiles.h"
#include "Totp.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <algorithm>
#include <stdexcept>

namespace ag {
namespace {
constexpr const char *kSettingsOrg = "security/autolockMinutes";

QStringList parseTags(const QVariant &v)
{
    // NB: a QString variant also reports canConvert<QStringList>() (as a
    // single-element list), so test the held type instead — the QML
    // editor passes tags as one comma-separated string.
    if (v.typeId() == QMetaType::QStringList || v.typeId() == QMetaType::QVariantList)
        return v.toStringList();
    const QString s = v.toString();
    QStringList out;
    for (const QString &part : s.split(QLatin1Char(','))) {
        const QString t = part.trimmed();
        if (!t.isEmpty())
            out.append(t);
    }
    return out;
}

QSettings &settings()
{
    static QSettings s;
    return s;
}
} // namespace

VaultManager::VaultManager(QObject *parent) : QObject(parent)
{
    m_entryModel.setDataSource(&m_data);
    m_groupModel.setDataSource(&m_data);

    m_autoLockMinutes = settings().value(QStringLiteral("security/autolockMinutes"), 5).toInt();
    m_clipboardClearSeconds =
        settings().value(QStringLiteral("security/clipboardClearSeconds"), 15).toInt();
    m_animations = settings().value(QStringLiteral("ui/animations"), true).toBool();
    m_minimizeToTray = settings().value(QStringLiteral("ui/minimizeToTray"), false).toBool();

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(250);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { saveNow(); });

    m_idleTimer.setSingleShot(true);
    connect(&m_idleTimer, &QTimer::timeout, this, [this] {
        if (m_unlocked)
            lock();
    });

    m_clipboardTimer.setSingleShot(true);
    connect(&m_clipboardTimer, &QTimer::timeout, this, [this] { clearClipboardIfOurs(); });

    m_externalTimer.setSingleShot(true);
    m_externalTimer.setInterval(500);
    connect(&m_externalTimer, &QTimer::timeout, this,
            [this] { handleExternalFileChange(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this,
            [this](const QString &) { m_externalTimer.start(); });

    // If the user copies something else, stop tracking our clipboard value.
    if (auto *clip = QGuiApplication::clipboard()) {
        connect(clip, &QClipboard::dataChanged, this, [this] {
            if (!m_clipboardValue.isEmpty()) {
                const QString current = QGuiApplication::clipboard()->text();
                if (current != m_clipboardValue) {
                    m_clipboardTimer.stop();
                    m_clipboardValue.clear();
                    m_clipboardValue.squeeze();
                }
            }
        });
    }

    qApp->installEventFilter(this);

#if defined(Q_OS_ANDROID)
    // Android can freeze/kill the process while backgrounded, so timers
    // alone cannot implement auto-lock there: stamp the moment we left
    // the foreground (and flush pending edits before the OS can kill us)
    // and lock on return if the auto-lock interval has elapsed.
    // QGuiApplication::instance() returns QCoreApplication*, hence the cast.
    if (auto *guiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(guiApp, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
                    if (state == Qt::ApplicationActive)
                        emit allFilesAccessChanged(); // refresh after Settings trip
                    if (!m_unlocked)
                        return;
                    if (state == Qt::ApplicationActive) {
                        if (m_inactiveSince.isValid() && m_autoLockMinutes > 0
                            && m_inactiveSince.secsTo(QDateTime::currentDateTimeUtc())
                                   >= qint64(m_autoLockMinutes) * 60) {
                            m_inactiveSince = {};
                            lock();
                            return;
                        }
                        m_inactiveSince = {};
                        resetIdleTimer();
                    } else if (!m_inactiveSince.isValid()) {
                        m_inactiveSince = QDateTime::currentDateTimeUtc();
                        saveNow();
                    }
                });
    }
#endif
}

QString VaultManager::defaultVaultPath() const
{
#if defined(Q_OS_ANDROID)
    // Always Documents/AetherGuardSync/ on Android so external tools
    // (the user's own Syncthing) can reach the vault file directly.
    // Writing there requires All Files Access (see LockScreen prompt);
    // the folder is created here best-effort once access is granted.
    {
        QString docsDir = QStandardPaths::writableLocation(
            QStandardPaths::DocumentsLocation);
        if (!docsDir.isEmpty()) {
            docsDir += QStringLiteral("/AetherGuardSync");
            QDir().mkpath(docsDir);
            return docsDir + QStringLiteral("/vault.agvault");
        }
    }
    // Fall through to app-private storage if Documents is unavailable.
#endif
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/vault.agvault");
}

bool VaultManager::hasAllFilesAccess() const
{
    return platform::hasAllFilesAccess();
}

void VaultManager::requestAllFilesAccess()
{
    platform::requestAllFilesAccess();
}

bool VaultManager::fileExists(const QString &path)
{
    return !path.isEmpty() && QFileInfo::exists(path);
}

QString VaultManager::localPathForUrl(const QUrl &url)
{
    QString error;
    const QString local = platform::localPathForUrl(url, &error);
    if (local.isEmpty() && !error.isEmpty())
        setError(tr("Could not import the selected file"));
    return local;
}

VaultManager::~VaultManager()
{
    if (m_unlocked)
        saveNow();
    wipe(m_vaultKey);
    wipe(m_masterPassword);
    wipe(m_pendingPassword);
    for (Entry &e : m_data.entries)
        wipe(e.password);
    m_data.entries.clear();
}

bool VaultManager::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::KeyPress:
    case QEvent::TouchBegin:
        if (m_unlocked)
            resetIdleTimer();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void VaultManager::resetIdleTimer()
{
    if (!m_unlocked || m_autoLockMinutes <= 0) {
        m_idleTimer.stop();
        return;
    }
    m_idleTimer.start(m_autoLockMinutes * 60 * 1000);
}

void VaultManager::pokeIdleTimer()
{
    resetIdleTimer();
}

void VaultManager::setBusy(bool b)
{
    if (m_busy != b) {
        m_busy = b;
        emit busyChanged();
    }
}
void VaultManager::setError(const QString &msg)
{
    if (m_error != msg) {
        m_error = msg;
        emit errorMessageChanged();
    }
}
void VaultManager::setStatus(const QString &msg)
{
    if (m_status != msg) {
        m_status = msg;
        emit statusMessageChanged();
    }
}

// --- Settings -----------------------------------------------------------------

void VaultManager::setAutoLockMinutes(int v)
{
    v = std::clamp(v, 0, 1440);
    if (m_autoLockMinutes == v)
        return;
    m_autoLockMinutes = v;
    settings().setValue(QStringLiteral("security/autolockMinutes"), v);
    resetIdleTimer();
    emit settingsChanged();
}
void VaultManager::setClipboardClearSeconds(int v)
{
    v = std::clamp(v, 0, 3600);
    if (m_clipboardClearSeconds == v)
        return;
    m_clipboardClearSeconds = v;
    settings().setValue(QStringLiteral("security/clipboardClearSeconds"), v);
    emit settingsChanged();
}
void VaultManager::setAnimationsEnabled(bool v)
{
    if (m_animations == v)
        return;
    m_animations = v;
    settings().setValue(QStringLiteral("ui/animations"), v);
    emit settingsChanged();
}
void VaultManager::setMinimizeToTray(bool v)
{
    if (m_minimizeToTray == v)
        return;
    m_minimizeToTray = v;
    settings().setValue(QStringLiteral("ui/minimizeToTray"), v);
    emit settingsChanged();
}

// --- Async orchestration ---------------------------------------------------------

void VaultManager::startAsync(Op op, std::function<OpenedVault()> work,
                              SecureBytes pendingPassword)
{
    if (m_busy)
        return;
    m_pendingOp = op;
    m_pendingPassword = std::move(pendingPassword);
    setBusy(true);
    setError(QString());

    if (!m_watcherFuture) {
        m_watcherFuture = new QFutureWatcher<OpenedVault>(this);
        connect(m_watcherFuture, &QFutureWatcher<OpenedVault>::finished, this,
                [this] {
            setBusy(false);
            OpenedVault opened;
            try {
                opened = m_watcherFuture->result();
            } catch (const std::exception &e) {
                const Op op = m_pendingOp;
                wipe(m_pendingPassword);
                m_pendingOp = Op::None;
                if (op == Op::Reload) {
                    // Remote vault uses a different master password (or is
                    // mid-sync): keep the user informed, keep local data.
                    if (!m_externalChange) {
                        m_externalChange = true;
                        emit externalChangePendingChanged();
                    }
                    setStatus(tr("Vault changed on another device. "
                                 "Unlock it there with this password, or accept "
                                 "the change after re-entering your password."));
                    emit vaultFileChangedExternally();
                } else {
                    QString msg = QString::fromUtf8(e.what());
                    if (msg.isEmpty() || msg == QStringLiteral("std::exception"))
                        msg = op == Op::Create
                                  ? tr("Could not create the vault file (check the destination folder and permissions)")
                                  : tr("Wrong master password, or the vault file is corrupted");
                    finishWithError(msg);
                }
                return;
            }
            const Op op = m_pendingOp;
            m_pendingOp = Op::None;
            try {
                if (op == Op::Create || op == Op::Open || op == Op::Reload) {
                    applyOpened(std::move(opened), m_pendingPath,
                                std::move(m_pendingPassword));
                } else if (op == Op::ChangePassword) {
                    // Password changed: swap key material + header in place.
                    SecureBytes newKey = std::move(opened.vaultKey);
                    m_header = std::move(opened.header);
                    wipe(m_vaultKey);
                    m_vaultKey = std::move(newKey);
                    wipe(m_masterPassword);
                    m_masterPassword = std::move(m_pendingPassword);
                    m_data.revision = opened.data.revision;
                    m_dirty = false; // changeVaultPassword already rewrote the file
                    m_lastFileHash = vaultFileFingerprint(m_vaultPath);
                    setStatus(tr("Master password changed"));
                    emit vaultSaved(m_vaultPath);
                }
            } catch (const std::exception &e) {
                wipe(m_pendingPassword);
                finishWithError(
                    QString::fromUtf8(e.what()).isEmpty()
                        ? tr("Unexpected error while opening the vault")
                        : QString::fromUtf8(e.what()));
                return;
            } catch (...) {
                wipe(m_pendingPassword);
                finishWithError(tr("Unexpected error while opening the vault"));
                return;
            }
            wipe(m_pendingPassword);
        });
    }
    auto future = QtConcurrent::run(std::move(work));
    m_watcherFuture->setFuture(future);
}

void VaultManager::finishWithError(const QString &msg)
{
    setError(msg.isEmpty() ? tr("Something went wrong") : msg);
    setStatus(QString());
}

void VaultManager::applyOpened(OpenedVault &&opened, const QString &path,
                               SecureBytes masterPassword)
{
    // Wipe the previous in-memory secrets before replacing them.
    for (Entry &e : m_data.entries)
        wipe(e.password);
    wipe(m_vaultKey);
    wipe(m_masterPassword);

    m_data = std::move(opened.data);
    m_vaultKey = std::move(opened.vaultKey);
    m_header = std::move(opened.header);
    m_masterPassword = std::move(masterPassword);
    m_vaultPath = path;

    const bool wasUnlocked = m_unlocked;
    m_unlocked = true;
    m_dirty = false; // just (re)loaded from disk: on-disk copy is current
    m_externalChange = false;
    emit externalChangePendingChanged();
    emit vaultPathChanged();
    emit unlockedChanged();
    m_lastFileHash = vaultFileFingerprint(m_vaultPath);
    rememberRecentVault(m_vaultPath);
    installWatcher();
    m_entryModel.invalidate();
    m_groupModel.invalidate();
    emit entriesChanged();
    resetIdleTimer();
    setStatus(wasUnlocked ? tr("Vault reloaded from disk")
                          : tr("Vault unlocked"));
}

void VaultManager::createVault(const QString &pathIn, const QString &password)
{
    if (pathIn.isEmpty() || password.isEmpty())
        return;
    if (password.size() < 8) {
        setError(tr("Master password must be at least 8 characters"));
        return;
    }
    // Absolute path: relative paths break if the working dir changes, and
    // "/C:/..." style paths from naive file:// stripping are normalised
    // by the vault layer.
    const QString path = QFileInfo(pathIn).absoluteFilePath();
    m_pendingPath = path;
    SecureBytes pw = toSecureBytes(password);
    VaultData data;
    data.createdAt = QDateTime::currentDateTimeUtc();
    const QList<QString> seed = {tr("General"), tr("Logins"), tr("Finance"),
                                 tr("Social"), tr("Work")};
    for (const QString &name : seed)
        data.groups.append(Group{QUuid::createUuid(), name});

    const KdfParams kdf = defaultKdfParams();
    SecureBytes pwCopy = pw;
    startAsync(Op::Create,
               [path, pw = std::move(pwCopy), kdf, data]() mutable {
                   return createVaultFile(path, pw, kdf, std::move(data));
               },
               std::move(pw));
}

void VaultManager::openVault(const QString &pathIn, const QString &password)
{
    if (pathIn.isEmpty() || password.isEmpty())
        return;
    const QString path = QFileInfo(pathIn).absoluteFilePath();
    m_pendingPath = path;
    SecureBytes pw = toSecureBytes(password);
    SecureBytes pwCopy = pw;
    startAsync(Op::Open,
               [path, pw = std::move(pwCopy)]() mutable {
                   return openVaultFile(path, pw);
               },
               std::move(pw));
}

void VaultManager::reloadFromDisk()
{
    if (m_vaultPath.isEmpty() || m_masterPassword.empty())
        return;
    SecureBytes pw = m_masterPassword; // secure_vector copy
    SecureBytes pwForJob = pw;
    const QString path = m_vaultPath;
    startAsync(Op::Reload,
               [path, pw = std::move(pwForJob)]() mutable {
                   return openVaultFile(path, pw);
               },
               std::move(pw));
}

void VaultManager::changeMasterPassword(const QString &oldPassword,
                                        const QString &newPassword)
{
    if (!m_unlocked || newPassword.size() < 8)
        return;
    // Verify the old password cheaply-by-rederiving? The vault is already
    // unlocked with a proven password; changing requires the current one
    // as confirmation, so re-derive with the *current* header salt and
    // compare wrapped decryption. Simpler and sound: attempt a fresh open
    // with oldPassword on the worker thread first inside the same job.
    const QString path = m_vaultPath;
    VaultData snapshot = m_data;
    SecureBytes vaultKeyCopy = m_vaultKey;
    VaultHeader headerCopy = m_header;
    SecureBytes newPw = toSecureBytes(newPassword);
    SecureBytes oldPw = toSecureBytes(oldPassword);
    SecureBytes newPwForJob = newPw;
    const KdfParams kdf = defaultKdfParams();
    startAsync(Op::ChangePassword,
               [path, snapshot = std::move(snapshot),
                vaultKey = std::move(vaultKeyCopy),
                header = std::move(headerCopy), oldPw = std::move(oldPw),
                newPw = std::move(newPwForJob), kdf]() mutable {
                   // Confirm old password by opening the file with it.
                   (void)openVaultFile(path, oldPw);
                   return changeVaultPassword(path, snapshot, header, vaultKey,
                                              newPw, kdf);
               },
               std::move(newPw));
}

void VaultManager::lock()
{
    if (!m_unlocked)
        return;
    saveNow();
    m_saveTimer.stop();
    m_idleTimer.stop();
    m_inactiveSince = {};
    clearClipboardIfOurs();
    m_clipboardTimer.stop();
    m_clipboardValue.clear();
    m_clipboardValue.squeeze();

    for (Entry &e : m_data.entries)
        wipe(e.password);
    m_data = VaultData{};
    wipe(m_vaultKey);
    wipe(m_masterPassword);
    wipe(m_pendingPassword);
    m_header = VaultHeader{};
    m_unlocked = false;
    m_dirty = false;
    m_externalChange = false;
    emit externalChangePendingChanged();
    emit unlockedChanged();
    emit entriesChanged();
    m_entryModel.invalidate();
    m_groupModel.invalidate();
    setStatus(tr("Vault locked"));
}

// --- Persistence ------------------------------------------------------------------

void VaultManager::markDirty()
{
    // Set before the (debounced) save runs. saveNow() skips the rewrite
    // entirely when nothing changed, so merely locking/exiting does not
    // re-encrypt and churn the file — keeps the vault file stable for
    // external sync tools (mtime/size only move on real edits).
    m_dirty = true;
    emit entriesChanged();
    if (m_unlocked)
        m_saveTimer.start();
}

bool VaultManager::saveNow()
{
    if (!m_unlocked || m_vaultPath.isEmpty() || m_vaultKey.empty())
        return false;
    m_saveTimer.stop();
    if (!m_dirty)
        return true; // on-disk copy is already current; don't rewrite it
    try {
        m_data.revision += 1;
        (void)saveVaultFile(m_vaultPath, m_data, m_header, m_vaultKey);
        m_dirty = false;
        // Fingerprint of what is now on disk, so the watcher ignores our
        // own write but notices external (e.g. Syncthing) deliveries.
        m_lastFileHash = vaultFileFingerprint(m_vaultPath);
        installWatcher();
        emit vaultSaved(m_vaultPath);
        return true;
    } catch (const std::exception &e) {
        setError(tr("Could not save vault: %1").arg(QString::fromUtf8(e.what())));
        return false;
    }
}

void VaultManager::flushSave()
{
    saveNow();
}

void VaultManager::installWatcher()
{
    if (m_vaultPath.isEmpty())
        return;
    if (!m_watcher.files().contains(m_vaultPath))
        m_watcher.addPath(m_vaultPath);
}

void VaultManager::handleExternalFileChange()
{
    const QByteArray fp = vaultFileFingerprint(m_vaultPath);
    if (fp == m_lastFileHash)
        return; // our own write
    installWatcher(); // path may have been replaced (watch dropped)
    if (!m_unlocked) {
        if (!m_externalChange) {
            m_externalChange = true;
            emit externalChangePendingChanged();
        }
        return;
    }
    // Another device (via Syncthing) changed the vault. Our editor state
    // is saved on every edit (debounced 250 ms), so reloading is safe
    // unless a save is literally in flight — the debounce makes that
    // window negligible, and reloadFromDisk re-reads from disk anyway.
    m_lastFileHash = fp;
    reloadFromDisk();
}

// --- Entry helpers ------------------------------------------------------------------

int VaultManager::indexOfEntry(const QUuid &id) const
{
    for (int i = 0; i < m_data.entries.size(); ++i)
        if (m_data.entries.at(i).id == id)
            return i;
    return -1;
}

Entry *VaultManager::entryById(const QUuid &id)
{
    const int i = indexOfEntry(id);
    return i >= 0 ? &m_data.entries[i] : nullptr;
}

void VaultManager::applyFields(Entry &e, const QVariantMap &fields, bool isNew)
{
    const auto get = [&fields](const char *key) { return fields.value(QLatin1String(key)); };
    if (isNew || fields.contains(QStringLiteral("title")))
        e.title = get("title").toString().trimmed();
    if (isNew || fields.contains(QStringLiteral("username")))
        e.username = get("username").toString().trimmed();
    if (fields.contains(QStringLiteral("password"))) {
        const QString pw = get("password").toString();
        // Empty password on edit means "keep current" (matches the original
        // app's edit form); on create it stores an empty password.
        if (isNew || !pw.isEmpty())
            e.password = toSecureBytes(pw);
    }
    if (isNew || fields.contains(QStringLiteral("url")))
        e.url = get("url").toString().trimmed();
    if (isNew || fields.contains(QStringLiteral("notes")))
        e.notes = get("notes").toString();
    if (isNew || fields.contains(QStringLiteral("totpSecret"))) {
        QString secret = get("totpSecret").toString().trimmed();
        // Accept a pasted otpauth:// URL: normalise to its Base32 secret.
        if (secret.startsWith(QStringLiteral("otpauth://"), Qt::CaseInsensitive)) {
            const auto parsed = totp::parseOtpauthUrl(secret);
            if (parsed.valid)
                secret = parsed.params.secretBase32;
        }
        e.totpSecret = secret;
    }
    if (isNew || fields.contains(QStringLiteral("groupId"))) {
        const QString gid = get("groupId").toString();
        e.groupId = gid.isEmpty() ? QUuid() : QUuid(gid);
    }
    if (isNew || fields.contains(QStringLiteral("tags")))
        e.tags = parseTags(get("tags"));
    if (isNew || fields.contains(QStringLiteral("favorite")))
        e.favorite = get("favorite").toBool();
    if (isNew || fields.contains(QStringLiteral("expiresAt"))) {
        const QString s = get("expiresAt").toString();
        e.expiresAt = s.isEmpty() ? QDateTime{} : QDateTime::fromString(s, Qt::ISODate);
    }
    e.modifiedAt = QDateTime::currentDateTimeUtc();
    if (isNew && !e.createdAt.isValid())
        e.createdAt = e.modifiedAt;
}

QString VaultManager::addEntry(const QVariantMap &fields)
{
    if (!m_unlocked)
        return {};
    Entry e;
    e.id = QUuid::createUuid();
    e.createdAt = QDateTime::currentDateTimeUtc();
    applyFields(e, fields, true);
    const int idx = m_data.entries.size();
    m_data.entries.append(std::move(e));
    m_entryModel.entryInsertedAt(idx);
    m_groupModel.invalidate();
    markDirty();
    resetIdleTimer();
    return m_data.entries.at(idx).id.toString(QUuid::WithoutBraces);
}

bool VaultManager::updateEntry(const QString &id, const QVariantMap &fields)
{
    if (!m_unlocked)
        return false;
    Entry *e = entryById(QUuid(id));
    if (!e)
        return false;
    applyFields(*e, fields, false);
    m_entryModel.entryChangedAt(indexOfEntry(QUuid(id)));
    m_groupModel.invalidate();
    markDirty();
    resetIdleTimer();
    return true;
}

bool VaultManager::deleteEntry(const QString &id)
{
    if (!m_unlocked)
        return false;
    const int idx = indexOfEntry(QUuid(id));
    if (idx < 0)
        return false;
    m_entryModel.entryRemovedAt(idx); // before erasing (see EntryModel)
    wipe(m_data.entries[idx].password);
    m_data.entries.removeAt(idx);
    m_groupModel.invalidate();
    markDirty();
    resetIdleTimer();
    return true;
}

QString VaultManager::duplicateEntry(const QString &id)
{
    if (!m_unlocked)
        return {};
    const int idx = indexOfEntry(QUuid(id));
    if (idx < 0)
        return {};
    Entry copy = m_data.entries.at(idx); // copies secure_vector (deep)
    copy.id = QUuid::createUuid();
    copy.title += tr(" (copy)");
    const auto now = QDateTime::currentDateTimeUtc();
    copy.createdAt = now;
    copy.modifiedAt = now;
    const int newIdx = m_data.entries.size();
    m_data.entries.append(std::move(copy));
    m_entryModel.entryInsertedAt(newIdx);
    m_groupModel.invalidate();
    markDirty();
    return m_data.entries.at(newIdx).id.toString(QUuid::WithoutBraces);
}

QVariantMap VaultManager::entryData(const QString &id, bool revealPassword)
{
    QVariantMap out;
    if (!m_unlocked)
        return out;
    const Entry *e = entryById(QUuid(id));
    if (!e)
        return out;
    out[QStringLiteral("id")] = e->id.toString(QUuid::WithoutBraces);
    out[QStringLiteral("title")] = e->title;
    out[QStringLiteral("username")] = e->username;
    out[QStringLiteral("password")] =
        revealPassword ? toString(e->password) : QStringLiteral("••••••••••");
    out[QStringLiteral("url")] = e->url;
    out[QStringLiteral("notes")] = e->notes;
    out[QStringLiteral("totpSecret")] = e->totpSecret;
    out[QStringLiteral("groupId")] = e->groupId.toString(QUuid::WithoutBraces);
    out[QStringLiteral("tags")] = e->tags;
    out[QStringLiteral("favorite")] = e->favorite;
    out[QStringLiteral("createdAt")] = e->createdAt.toString(Qt::ISODate);
    out[QStringLiteral("modifiedAt")] = e->modifiedAt.toString(Qt::ISODate);
    out[QStringLiteral("expiresAt")] =
        e->expiresAt.isValid() ? e->expiresAt.toString(Qt::ISODate) : QString();
    out[QStringLiteral("hasTotp")] = !e->totpSecret.trimmed().isEmpty();
    out[QStringLiteral("attachmentCount")] = static_cast<int>(e->attachments.size());
    return out;
}

QString VaultManager::revealPassword(const QString &id)
{
    if (!m_unlocked)
        return {};
    const Entry *e = entryById(QUuid(id));
    return e ? toString(e->password) : QString();
}

// --- Groups --------------------------------------------------------------------------

QString VaultManager::addGroup(const QString &name)
{
    if (!m_unlocked || name.trimmed().isEmpty())
        return {};
    Group g{QUuid::createUuid(), name.trimmed()};
    m_data.groups.append(g);
    m_groupModel.invalidate();
    markDirty();
    return g.id.toString(QUuid::WithoutBraces);
}

bool VaultManager::renameGroup(const QString &id, const QString &name)
{
    if (!m_unlocked || name.trimmed().isEmpty())
        return false;
    for (Group &g : m_data.groups) {
        if (g.id == QUuid(id)) {
            g.name = name.trimmed();
            m_groupModel.invalidate();
            markDirty();
            return true;
        }
    }
    return false;
}

bool VaultManager::deleteGroup(const QString &id)
{
    if (!m_unlocked)
        return false;
    const QUuid gid(id);
    for (int i = 0; i < m_data.groups.size(); ++i) {
        if (m_data.groups.at(i).id == gid) {
            m_data.groups.removeAt(i);
            for (Entry &e : m_data.entries)
                if (e.groupId == gid)
                    e.groupId = QUuid();
            m_entryModel.invalidate();
            m_groupModel.invalidate();
            markDirty();
            return true;
        }
    }
    return false;
}

// --- Clipboard ------------------------------------------------------------------------

void VaultManager::copySensitive(const QString &text)
{
    QClipboard *clip = QGuiApplication::clipboard();
    if (!clip)
        return;
    // Android 13+: mark the clip sensitive so the secret never shows in a
    // clipboard preview. Falls back to plain QClipboard where unsupported.
    if (!platform::setSensitiveClipboardText(text))
        clip->setText(text);
    m_clipboardValue = text;
    if (m_clipboardClearSeconds > 0)
        m_clipboardTimer.start(m_clipboardClearSeconds * 1000);
    else
        m_clipboardTimer.stop();
    resetIdleTimer();
}

void VaultManager::clearClipboardIfOurs()
{
    if (m_clipboardValue.isEmpty())
        return;
    QClipboard *clip = QGuiApplication::clipboard();
    if (clip && clip->text() == m_clipboardValue)
        clip->clear();
    m_clipboardValue.clear();
    m_clipboardValue.squeeze();
}

void VaultManager::copyText(const QString &text)
{
    if (!text.isEmpty())
        copySensitive(text);
}

bool VaultManager::copyUsername(const QString &id)
{
    Entry *e = entryById(QUuid(id));
    if (!e || e->username.isEmpty())
        return false;
    copySensitive(e->username);
    return true;
}

bool VaultManager::copyPassword(const QString &id)
{
    Entry *e = entryById(QUuid(id));
    if (!e)
        return false;
    copySensitive(toString(e->password));
    return true;
}

bool VaultManager::copyTotp(const QString &id)
{
    Entry *e = entryById(QUuid(id));
    if (!e || e->totpSecret.trimmed().isEmpty())
        return false;
    const QString code = totp::codeAt(totp::Params{e->totpSecret},
                                      QDateTime::currentDateTimeUtc());
    copySensitive(code);
    return true;
}

bool VaultManager::openEntryUrl(const QString &id)
{
    Entry *e = entryById(QUuid(id));
    if (!e || e->url.isEmpty())
        return false;
    QString url = e->url;
    if (!url.contains(QStringLiteral("://")))
        url.prepend(QStringLiteral("https://"));
    return QDesktopServices::openUrl(QUrl(url));
}

// --- Attachments ------------------------------------------------------------------------

QVariantList VaultManager::attachmentsOf(const QString &id)
{
    QVariantList out;
    Entry *e = entryById(QUuid(id));
    if (!e)
        return out;
    for (const Attachment &a : e->attachments) {
        QVariantMap m;
        m[QStringLiteral("name")] = a.name;
        m[QStringLiteral("size")] = a.data.size();
        out.append(m);
    }
    return out;
}

bool VaultManager::addAttachment(const QString &id, const QUrl &fileUrl)
{
    Entry *e = entryById(QUuid(id));
    if (!e)
        return false;
    // Desktop pickers give file://, Android SAF gives content:// — both
    // are read through the platform bridge.
    QByteArray data;
    if (!platform::readFileFromUrl(fileUrl, data) || data.size() > 25 * 1024 * 1024)
        return false;
    Attachment a;
    QString name = QFileInfo(platform::displayNameForUrl(fileUrl)).fileName();
    a.name = name.isEmpty() ? QStringLiteral("attachment") : name;
    a.data = std::move(data);
    e->attachments.push_back(std::move(a));
    m_entryModel.entryChangedAt(indexOfEntry(e->id));
    markDirty();
    return true;
}

bool VaultManager::removeAttachment(const QString &id, int index)
{
    Entry *e = entryById(QUuid(id));
    if (!e || index < 0 || index >= static_cast<int>(e->attachments.size()))
        return false;
    e->attachments.erase(e->attachments.begin() + index);
    m_entryModel.entryChangedAt(indexOfEntry(e->id));
    markDirty();
    return true;
}

bool VaultManager::saveAttachmentAs(const QString &id, int index, const QUrl &fileUrl)
{
    Entry *e = entryById(QUuid(id));
    if (!e || index < 0 || index >= static_cast<int>(e->attachments.size()))
        return false;
    const Attachment &a = e->attachments.at(static_cast<size_t>(index));
    return platform::writeFileToUrl(fileUrl, a.data);
}

// --- Password tools -----------------------------------------------------------------------

QString VaultManager::generatePassword(int length, bool upper, bool lower,
                                       bool digits, bool symbols,
                                       bool excludeAmbiguous)
{
    try {
        GeneratorOptions opt;
        opt.length = std::clamp(length, 4, 512);
        opt.upper = upper;
        opt.lower = lower;
        opt.digits = digits;
        opt.symbols = symbols;
        opt.excludeAmbiguous = excludeAmbiguous;
        return toString(ag::generatePassword(opt));
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
        return {};
    }
}

QVariantMap VaultManager::passwordStrength(const QString &password)
{
    const StrengthInfo s = evaluateStrength(password);
    QVariantMap m;
    m[QStringLiteral("score")] = s.score;
    m[QStringLiteral("entropy")] = s.entropyBits;
    m[QStringLiteral("label")] = s.label;
    return m;
}

// --- TOTP -----------------------------------------------------------------------------------

QString VaultManager::totpCode(const QString &secretOrUrl)
{
    try {
        QString secret = secretOrUrl.trimmed();
        totp::Params p;
        if (secret.startsWith(QStringLiteral("otpauth://"), Qt::CaseInsensitive)) {
            const auto parsed = totp::parseOtpauthUrl(secret);
            if (!parsed.valid)
                return {};
            p = parsed.params;
        } else {
            p.secretBase32 = secret;
        }
        return totp::codeAt(p, QDateTime::currentDateTimeUtc());
    } catch (...) {
        return {};
    }
}

int VaultManager::totpSecondsRemaining(const QString &secretOrUrl)
{
    try {
        totp::Params p;
        const QString secret = secretOrUrl.trimmed();
        if (secret.startsWith(QStringLiteral("otpauth://"), Qt::CaseInsensitive)) {
            const auto parsed = totp::parseOtpauthUrl(secret);
            if (!parsed.valid)
                return 0;
            p = parsed.params;
        } else {
            p.secretBase32 = secret;
        }
        return totp::secondsRemaining(p, QDateTime::currentDateTimeUtc());
    } catch (...) {
        return 0;
    }
}

bool VaultManager::isValidTotpSecret(const QString &secretOrUrl)
{
    try {
        QString secret = secretOrUrl.trimmed();
        if (secret.startsWith(QStringLiteral("otpauth://"), Qt::CaseInsensitive))
            return totp::parseOtpauthUrl(secret).valid;
        (void)totp::base32Decode(secret);
        return !secret.isEmpty();
    } catch (...) {
        return false;
    }
}

// --- Export / recents -------------------------------------------------------------------------

namespace {
QString csvEscape(const QString &s)
{
    QString out = s;
    if (out.contains(QLatin1Char(',')) || out.contains(QLatin1Char('"'))
        || out.contains(QLatin1Char('\n'))) {
        out.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        out.prepend(QLatin1Char('"'));
        out.append(QLatin1Char('"'));
    }
    return out;
}
} // namespace

bool VaultManager::exportCsv(const QUrl &fileUrl)
{
    if (!m_unlocked)
        return false;
    QString out = QStringLiteral("title,username,password,url,notes,totp,tags,created,modified\n");
    for (const Entry &e : m_data.entries) {
        const QStringList row = {
            csvEscape(e.title), csvEscape(e.username),
            csvEscape(toString(e.password)), csvEscape(e.url),
            csvEscape(e.notes), csvEscape(e.totpSecret),
            csvEscape(e.tags.join(QStringLiteral(";"))),
            e.createdAt.toString(Qt::ISODate), e.modifiedAt.toString(Qt::ISODate)};
        out += row.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    return platform::writeFileToUrl(fileUrl, out.toUtf8());
}

bool VaultManager::exportVaultCopy(const QUrl &fileUrl)
{
    if (m_vaultPath.isEmpty())
        return false;
    if (m_unlocked)
        saveNow(); // fold in any debounced edits before copying
    QFile f(m_vaultPath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    return platform::writeFileToUrl(fileUrl, f.readAll());
}

QStringList VaultManager::recentVaults()
{
    return settings()
        .value(QStringLiteral("vault/recent"))
        .toStringList();
}

QString VaultManager::lastVaultPath()
{
    const QStringList recents = recentVaults();
    return recents.isEmpty() ? QString() : recents.first();
}

void VaultManager::rememberRecentVault(const QString &path)
{
    QStringList recents = recentVaults();
    recents.removeAll(path);
    recents.prepend(path);
    while (recents.size() > 5)
        recents.removeLast();
    settings().setValue(QStringLiteral("vault/recent"), recents);
}

} // namespace ag
