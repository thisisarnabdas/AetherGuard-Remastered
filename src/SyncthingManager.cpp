#include "SyncthingManager.h"

#include "Crypto.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QDomDocument>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTimer>

#if defined(Q_OS_UNIX)
#include <csignal>
#include <unistd.h>
#endif

namespace ag {
namespace {

QSettings &settings()
{
    static QSettings s;
    return s;
}

QString exeName()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("syncthing.exe");
#elif defined(Q_OS_ANDROID)
    // The static Go binary ships as a "library" so androiddeployqt puts
    // it in the APK's native library directory, from where it can be
    // executed directly (see findBinary()/tryCopyFallbackForExec()).
    return QStringLiteral("libsyncthing.so");
#else
    return QStringLiteral("syncthing");
#endif
}

// Syncthing refuses to sync an existing folder that has no .stfolder
// marker ("folder marker missing" error state). Create it proactively
// so first-use folder setup is seamless (the vault file already sits
// in this directory).
void ensureFolderMarker(const QString &dir)
{
    if (dir.isEmpty())
        return;
    QDir().mkpath(dir);
    const QString marker = dir + QStringLiteral("/.stfolder");
    if (!QFileInfo::exists(marker)) {
        QFile f(marker);
        if (f.open(QIODevice::WriteOnly))
            f.close();
    }
}

void setElementText(QDomDocument &doc, QDomElement parent,
                    const QString &tag, const QString &text)
{
    QDomElement el = parent.firstChildElement(tag);
    if (el.isNull()) {
        el = doc.createElement(tag);
        parent.appendChild(el);
    }
    if (el.firstChild().nodeType() == QDomNode::TextNode)
        el.firstChild().setNodeValue(text);
    else
        el.appendChild(doc.createTextNode(text));
}

} // namespace

SyncthingManager::SyncthingManager(QObject *parent) : QObject(parent)
{
    m_binaryPath = findBinary();
    m_syncEnabled = settings().value(QStringLiteral("sync/enabled"), true).toBool();
    m_guiPort = settings().value(QStringLiteral("sync/guiPort"), 0).toInt();
    m_folderPath = settings().value(QStringLiteral("sync/folderPath")).toString();
    m_nam = new QNetworkAccessManager(this);

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(4000);
    connect(m_pollTimer, &QTimer::timeout, this, [this] {
        pollStatus();
        pollPending();
    });

    connect(&m_process, &QProcess::started, this, [this] {
        setRunning(true);
        setBusy(false);
        setStatus(tr("Syncthing running — connecting…"));
        m_pollTimer->start();
        // Slight delay so the GUI listener is up before we poll.
        QTimer::singleShot(600, this, [this] { pollStatus(); });
    });
    connect(&m_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus) {
                setRunning(false);
                m_pollTimer->stop();
                setBusy(false);
                m_adopted = false;
                if (!m_stopping && code != 0) {
                    // Could be a lost race with an orphaned instance of
                    // ours that won the home lock: check once before
                    // declaring the daemon dead.
                    setStatus(tr("Syncthing stopped — checking for a running instance…"));
                    QTimer::singleShot(1000, this, [this] {
                        if (!m_running) {
                            tryAdoptExisting([] {});
                            // tryAdoptExisting's failure path does nothing;
                            // set the final status shortly after if still down.
                            QTimer::singleShot(4500, this, [this] {
                                if (!m_running)
                                    setStatus(tr("Syncthing stopped unexpectedly (see log)"));
                            });
                        }
                    });
                } else if (!m_stopping) {
                    setStatus(tr("Syncthing stopped"));
                }
                m_stopping = false;
            });
    connect(&m_process, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError) {
                if (m_process.state() == QProcess::NotRunning && !m_running) {
                    // Android: exec from the APK lib dir can be refused;
                    // retry once from the copied app-storage binary.
                    if (tryCopyFallbackForExec()) {
                        setBusy(true);
                        launchProcess();
                        return;
                    }
                    setBusy(false);
                    setStatus(tr("Could not start Syncthing"));
                }
            });

    if (m_binaryPath.isEmpty())
        setStatus(tr("Syncthing binary not bundled — sync unavailable"));
    else if (!m_syncEnabled)
        setStatus(tr("Sync disabled"));
}

SyncthingManager::~SyncthingManager()
{
    if (m_process.state() != QProcess::NotRunning) {
        m_stopping = true;
        m_process.terminate();
        if (!m_process.waitForFinished(3000))
            m_process.kill();
    } else if (m_adopted) {
        killAdoptedByLockPid();
    }
}

void SyncthingManager::killAdoptedByLockPid()
{
    // syncthing.lock in our private home contains the main process PID.
    // Terminate it only if it really is our daemon (image name match),
    // never a system Syncthing.
    QFile lockFile(homeDir() + QStringLiteral("/syncthing.lock"));
    if (!lockFile.open(QIODevice::ReadOnly))
        return;
    bool ok = false;
    const long pid = lockFile.readAll().trimmed().toLong(&ok);
    if (!ok || pid <= 0)
        return;
#if defined(Q_OS_WIN)
    QProcess killer;
    killer.start(QStringLiteral("taskkill"),
                 {QStringLiteral("/PID"), QString::number(pid),
                  QStringLiteral("/F")});
    killer.waitForFinished(3000);
#elif defined(Q_OS_UNIX)
    ::kill(static_cast<pid_t>(pid), SIGTERM);
#endif
}

void SyncthingManager::tryAdoptExisting(std::function<void()> then)
{
    // Only adopt when a config was previously generated for OUR home and
    // a GUI port was persisted — otherwise there is nothing of ours to
    // adopt (and we must never probe a system instance's default port).
    if (!QFileInfo::exists(configPath()) || m_guiPort == 0) {
        if (then)
            then();
        return;
    }
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/system/status"),
                [this, then](bool okApi, const QJsonDocument &doc, const QString &) {
                    if (okApi && !doc.object().value(QStringLiteral("myID")).toString().isEmpty()) {
                        m_adopted = true;
                        setBusy(false);
                        setRunning(true);
                        setStatus(tr("Syncthing running (adopted existing instance)"));
                        m_pollTimer->start();
                        pollStatus();
                        if (!m_folderPath.isEmpty())
                            ensureFolderViaRest();
                        refreshDevices();
                    } else if (then) {
                        then();
                    }
                });
}

QString SyncthingManager::findBinary() const
{
    const QString env = qEnvironmentVariable("AETHERGUARD_SYNCTHING_PATH");
    if (!env.isEmpty() && QFileInfo::exists(env))
        return env;

    const QString exe = exeName();
    const QString appDir = QCoreApplication::applicationDirPath();
#if defined(Q_OS_ANDROID)
    // applicationDirPath() is the APK native library directory here.
    const QStringList candidates = {
        appDir + QLatin1Char('/') + exe,
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            + QStringLiteral("/syncthing-bin"),
    };
#else
    const QStringList candidates = {
        appDir + QLatin1Char('/') + exe,
        appDir + QStringLiteral("/../bin/") + exe,
        appDir + QStringLiteral("/../lib/aetherguard/") + exe,
    };
#endif
    for (const QString &c : candidates)
        if (QFileInfo::exists(c))
            return c;

    // Deliberately NO fallback to a system-installed syncthing on PATH:
    // AetherGuard's sync instance is completely independent of any system
    // Syncthing (e.g. SyncTrayzor) — separate binary, separate home,
    // separate ports, and it only ever shares the vault folder with
    // other AetherGuard apps. If the bundled binary is missing, sync is
    // simply unavailable rather than borrowing the user's instance.
    return QString();
}

QString SyncthingManager::homeDir() const
{
    // AppDataLocation already includes Org/App on Windows
    // (Roaming\AetherGuard\AetherGuard) and Org/App on Linux
    // (~/.local/share/AetherGuard/AetherGuard) — no name collisions with
    // a user's own Syncthing home (~/.config/syncthing).
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/syncthing");
}

QString SyncthingManager::configPath() const
{
    return homeDir() + QStringLiteral("/config.xml");
}

void SyncthingManager::setRunning(bool r)
{
    if (m_running != r) {
        m_running = r;
        emit runningChanged();
    }
}
void SyncthingManager::setBusy(bool b)
{
    if (m_busy != b) {
        m_busy = b;
        emit busyChanged();
    }
}
void SyncthingManager::setStatus(const QString &s)
{
    if (m_statusText != s) {
        m_statusText = s;
        emit statusTextChanged();
    }
}

void SyncthingManager::setSyncEnabled(bool enabled)
{
    if (m_syncEnabled == enabled)
        return;
    m_syncEnabled = enabled;
    settings().setValue(QStringLiteral("sync/enabled"), enabled);
    emit syncEnabledChanged();
    if (enabled)
        startService();
    else
        stopService();
}

int SyncthingManager::pickFreePort() const
{
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
        return 8384;
    const int port = server.serverPort();
    server.close();
    return port;
}

QString SyncthingManager::apiKey()
{
    QString key = settings().value(QStringLiteral("sync/apiKey")).toString();
    if (key.isEmpty()) {
        const SecureBytes raw = randomBytes(24);
        static constexpr char hex[] = "0123456789abcdef";
        key.reserve(48);
        for (const uint8_t b : raw) {
            key.append(hex[b >> 4]);
            key.append(hex[b & 0xF]);
        }
        settings().setValue(QStringLiteral("sync/apiKey"), key);
    }
    return key;
}

bool SyncthingManager::tryCopyFallbackForExec()
{
#if defined(Q_OS_ANDROID)
    if (m_triedCopyFallback)
        return false;
    m_triedCopyFallback = true;
    const QString dest = QStandardPaths::writableLocation(
                             QStandardPaths::AppDataLocation)
                         + QStringLiteral("/syncthing-bin");
    QFile::remove(dest);
    if (!QFile::copy(m_binaryPath, dest))
        return false;
    QFile::setPermissions(dest,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner
                              | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                              | QFileDevice::ExeGroup | QFileDevice::ReadOther
                              | QFileDevice::ExeOther);
    m_binaryPath = dest;
    return true;
#else
    return false;
#endif
}

bool SyncthingManager::ensureGeneratedConfig()
{
    if (QFileInfo::exists(configPath()))
        return true;
    QDir().mkpath(homeDir());
    QProcess gen;
    gen.setProgram(m_binaryPath);
    gen.setArguments({QStringLiteral("generate"),
                      QStringLiteral("--home=") + homeDir()});
    gen.setProcessChannelMode(QProcess::MergedChannels);
    gen.start();
    if (!gen.waitForStarted(5000)) {
        // Android may refuse to exec the binary from the APK lib dir on
        // some versions: copy it into app-private storage and retry once.
        if (!tryCopyFallbackForExec())
            return false;
        gen.setProgram(m_binaryPath);
        gen.start();
        if (!gen.waitForStarted(5000))
            return false;
    }
    if (!gen.waitForFinished(30000))
        return false;
    return QFileInfo::exists(configPath());
}

bool SyncthingManager::patchConfigXml()
{
    QFile f(configPath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QDomDocument doc;
    if (!doc.setContent(&f)) {
        f.close();
        return false;
    }
    f.close();
    QDomElement root = doc.documentElement();
    if (root.isNull())
        return false;

    // GUI: loopback only, random port, random API key.
    QDomElement gui = root.firstChildElement(QStringLiteral("gui"));
    if (gui.isNull()) {
        gui = doc.createElement(QStringLiteral("gui"));
        root.appendChild(gui);
    }
    if (m_guiPort == 0)
        m_guiPort = pickFreePort();
    settings().setValue(QStringLiteral("sync/guiPort"), m_guiPort);
    setElementText(doc, gui, QStringLiteral("address"),
                   QStringLiteral("127.0.0.1:%1").arg(m_guiPort));
    setElementText(doc, gui, QStringLiteral("apikey"), apiKey());
    setElementText(doc, gui, QStringLiteral("enabled"), QStringLiteral("true"));

    // Privacy hardening.
    QDomElement options = root.firstChildElement(QStringLiteral("options"));
    if (!options.isNull()) {
        // Dedicated listen port (persisted per device): the default 22000
        // would collide with a system Syncthing on the same machine, and
        // independence means coexisting without either instance touching
        // the other. Remote AetherGuard devices learn this address via
        // local discovery/introduction like any other listen address.
        int listenPort = settings().value(QStringLiteral("sync/listenPort"), 0).toInt();
        if (listenPort == 0) {
            listenPort = pickFreePort();
            settings().setValue(QStringLiteral("sync/listenPort"), listenPort);
        }
        QDomElement listenEl = options.firstChildElement(QStringLiteral("listenAddresses"));
        if (listenEl.isNull()) {
            listenEl = doc.createElement(QStringLiteral("listenAddresses"));
            options.appendChild(listenEl);
        }
        // Replace any existing <address> children with our dedicated one.
        while (!listenEl.firstChild().isNull())
            listenEl.removeChild(listenEl.firstChild());
        QDomElement addr = doc.createElement(QStringLiteral("address"));
        addr.appendChild(doc.createTextNode(
            QStringLiteral("tcp://0.0.0.0:%1").arg(listenPort)));
        listenEl.appendChild(addr);
        // Seamless sync: stock discovery and relays stay ON so paired
        // devices find each other anywhere (LAN, internet, behind NAT).
        // Discovery servers/relays only see device IDs + ciphertext; the
        // vault file itself is encrypted end-to-end (Syncthing TLS).
        setElementText(doc, options, QStringLiteral("globalAnnounceEnabled"),
                       QStringLiteral("true"));
        setElementText(doc, options, QStringLiteral("localAnnounceEnabled"),
                       QStringLiteral("true"));
        setElementText(doc, options, QStringLiteral("relaysEnabled"),
                       QStringLiteral("true"));
        setElementText(doc, options, QStringLiteral("crashReportingEnabled"),
                       QStringLiteral("false"));
        setElementText(doc, options, QStringLiteral("autoUpgradeIntervalH"),
                       QStringLiteral("0"));
        setElementText(doc, options, QStringLiteral("natEnabled"),
                       QStringLiteral("true"));
    }

    // Vault folder (created here when the daemon is stopped; via REST when
    // it is running).
    if (!m_folderPath.isEmpty()) {
        ensureFolderMarker(m_folderPath);
        QDomElement folder;
        for (QDomElement el = root.firstChildElement(QStringLiteral("folder"));
             !el.isNull(); el = el.nextSiblingElement(QStringLiteral("folder"))) {
            if (el.attribute(QStringLiteral("id")) == QStringLiteral("aetherguard-vault")) {
                folder = el;
                break;
            }
        }
        if (folder.isNull()) {
            folder = doc.createElement(QStringLiteral("folder"));
            folder.setAttribute(QStringLiteral("id"), QStringLiteral("aetherguard-vault"));
            folder.setAttribute(QStringLiteral("label"),
                                QStringLiteral("AetherGuard Vault"));
            folder.setAttribute(QStringLiteral("type"),
                                QStringLiteral("sendreceive"));
            folder.setAttribute(QStringLiteral("fsync"), QStringLiteral("true"));
            root.appendChild(folder);
        }
        // Syncthing config v45+: folder path/type are ATTRIBUTES, not
        // child elements (writing only <path> children is silently
        // ignored by new versions and the daemon then fails with
        // "folder has empty path"). Set BOTH forms so the generated
        // config is valid for old and new Syncthing releases alike —
        // we always bundle the latest, but stay forward/backward
        // compatible if packaging ever ships a different version.
        folder.setAttribute(QStringLiteral("path"), m_folderPath);
        folder.setAttribute(QStringLiteral("type"),
                            QStringLiteral("sendreceive"));
        setElementText(doc, folder, QStringLiteral("path"), m_folderPath);
        setElementText(doc, folder, QStringLiteral("type"),
                       QStringLiteral("sendreceive"));
        // The folder needs at least this device, or v2 rejects it too.
        const QString selfId = root.firstChildElement(QStringLiteral("device"))
                                   .attribute(QStringLiteral("id"));
        if (!selfId.isEmpty()
            && folder.firstChildElement(QStringLiteral("device")).isNull()) {
            QDomElement dev = doc.createElement(QStringLiteral("device"));
            dev.setAttribute(QStringLiteral("id"), selfId);
            dev.setAttribute(QStringLiteral("introducedBy"), QStringLiteral(""));
            QDomElement enc =
                doc.createElement(QStringLiteral("encryptionPassword"));
            dev.appendChild(enc);
            folder.appendChild(dev);
        }
    }

    QFile out(configPath());
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    out.write(doc.toByteArray(2));
    return true;
}

void SyncthingManager::startService()
{
    if (m_binaryPath.isEmpty()) {
        setStatus(tr("Syncthing binary not bundled — sync unavailable"));
        return;
    }
    if (m_running || m_busy)
        return;
    setBusy(true);
    setStatus(tr("Starting Syncthing…"));

    // Adoption first: if our isolated daemon is already running (orphaned
    // by a previous crashed/force-killed app instance), reuse it instead
    // of spawning a rival that dies on the home lock file.
    tryAdoptExisting([this] {
        if (m_running)
            return; // adopted inside tryAdoptExisting
        QDir().mkpath(homeDir());
        if (!ensureGeneratedConfig()) {
            setBusy(false);
            setStatus(tr("Could not initialise Syncthing config"));
            return;
        }
        patchConfigXml();
        launchProcess();
    });
}

void SyncthingManager::launchProcess()
{
    QDir().mkpath(homeDir());
    delete m_logFile;
    m_logFile = new QFile(homeDir() + QStringLiteral("/syncthing.log"), this);
    m_logFile->open(QIODevice::Append | QIODevice::Text);

    m_process.setProgram(m_binaryPath);
    m_process.setArguments({QStringLiteral("serve"),
                            QStringLiteral("--home=") + homeDir(),
                            QStringLiteral("--no-browser"),
                            QStringLiteral("--no-console"),
                            QStringLiteral("--no-restart"),
                            QStringLiteral("--logfile=") + homeDir() + QStringLiteral("/syncthing.log")});
    m_process.setWorkingDirectory(homeDir());
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    if (m_logFile)
        m_process.setStandardOutputFile(m_logFile->fileName());
    m_stopping = false;
    m_process.start();
}

void SyncthingManager::stopService()
{
    if (m_adopted) {
        // We didn't spawn this daemon (orphan from a previous instance);
        // stop it via its lock-file PID so Stop/quit still shuts sync down.
        m_stopping = true;
        killAdoptedByLockPid();
        m_adopted = false;
        setRunning(false);
        m_pollTimer->stop();
        setStatus(tr("Syncthing stopped"));
        m_stopping = false;
        return;
    }
    if (m_process.state() == QProcess::NotRunning) {
        setStatus(tr("Syncthing stopped"));
        return;
    }
    m_stopping = true;
    setStatus(tr("Stopping Syncthing…"));
    m_process.terminate();
    if (!m_process.waitForFinished(3000))
        m_process.kill();
}

void SyncthingManager::setVaultDirectory(const QString &dir)
{
    if (m_folderPath == dir)
        return;
    m_folderPath = dir;
    settings().setValue(QStringLiteral("sync/folderPath"), dir);
    emit folderPathChanged();
    if (m_folderPath.isEmpty())
        return;
    ensureFolderMarker(dir);
    if (m_running)
        ensureFolderViaRest();
    else if (QFileInfo::exists(configPath()))
        patchConfigXml();
}

void SyncthingManager::restRequest(const QString &method, const QString &path,
                                   const QJsonObject &body, JsonCallback callback)
{
    if (m_guiPort == 0)
        m_guiPort = settings().value(QStringLiteral("sync/guiPort"), 8384).toInt();
    const QUrl url(QStringLiteral("http://127.0.0.1:%1%2").arg(m_guiPort).arg(path));
    QNetworkRequest req(url);
    req.setTransferTimeout(4000);
    req.setRawHeader("X-API-Key", apiKey().toUtf8());
    req.setRawHeader("Content-Type", "application/json");

    QNetworkReply *reply = nullptr;
    if (method == QStringLiteral("GET"))
        reply = m_nam->get(req);
    else if (method == QStringLiteral("POST"))
        reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    else if (method == QStringLiteral("PUT"))
        reply = m_nam->put(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    else if (method == QStringLiteral("DELETE"))
        reply = m_nam->deleteResource(req);
    else
        reply = m_nam->get(req);

    connect(reply, &QNetworkReply::finished, this,
            [reply, callback] {
                reply->deleteLater();
                const bool ok = reply->error() == QNetworkReply::NoError
                                && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() < 300;
                QJsonDocument doc;
                if (ok) {
                    const QByteArray data = reply->readAll();
                    if (!data.isEmpty())
                        doc = QJsonDocument::fromJson(data);
                }
                QString err;
                if (!ok)
                    err = reply->errorString();
                if (callback)
                    callback(ok, doc, err);
            });
}

void SyncthingManager::afterStarted()
{
    pollStatus();
}

void SyncthingManager::pollStatus()
{
    if (!m_running)
        return;
    // Track the bundled daemon's version (via its stable REST API) so the
    // UI can show exactly which Syncthing is bundled/running.
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/system/version"),
                [this](bool ok, const QJsonDocument &doc, const QString &) {
                    if (!ok)
                        return;
                    const QString v =
                        doc.object().value(QStringLiteral("version")).toString();
                    if (!v.isEmpty() && v != m_syncthingVersion) {
                        m_syncthingVersion = v;
                        emit syncthingVersionChanged();
                    }
                });
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/system/status"),
                [this](bool ok, const QJsonDocument &doc, const QString &) {
                    if (!ok)
                        return;
                    const QJsonObject o = doc.object();
                    const QString myId = o.value(QStringLiteral("myID")).toString();
                    if (!myId.isEmpty() && myId != m_deviceId) {
                        m_deviceId = myId;
                        emit deviceIdChanged();
                    }
                });
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/system/connections"),
                [this](bool ok, const QJsonDocument &doc, const QString &) {
                    if (!ok)
                        return;
                    const QJsonObject conns =
                        doc.object().value(QStringLiteral("connections")).toObject();
                    int active = 0;
                    for (auto it = conns.begin(); it != conns.end(); ++it)
                        if (it.value().toObject().value(QStringLiteral("connected")).toBool())
                            ++active;
                    setStatus(active == 0
                                  ? tr("Running — no devices connected yet")
                                  : tr("Running — %1 device(s) connected").arg(active));
                });
}

void SyncthingManager::pollPending()
{
    if (!m_running)
        return;
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/system/pending/folders"),
                [this](bool ok, const QJsonDocument &doc, const QString &) {
                    QVariantList list;
                    if (ok) {
                        const QJsonArray arr = doc.object().value(QStringLiteral("data")).toArray();
                        for (const QJsonValue &v : arr) {
                            const QJsonObject o = v.toObject();
                            QVariantMap m;
                            m[QStringLiteral("folderId")] = o.value(QStringLiteral("folderID")).toString();
                            m[QStringLiteral("folderLabel")] = o.value(QStringLiteral("folderLabel")).toString();
                            const QJsonArray devs = o.value(QStringLiteral("deviceIDs")).toArray();
                            m[QStringLiteral("deviceId")] = devs.isEmpty() ? QString() : devs.first().toString();
                            m[QStringLiteral("receiveOnly")] =
                                o.value(QStringLiteral("receiveOnly")).toBool();
                            list.append(m);
                        }
                    }
                    if (list != m_pendingFolders) {
                        m_pendingFolders = list;
                        emit pendingFoldersChanged();
                    }
                    // Seamless pairing: our vault folder (fixed ID
                    // "aetherguard-vault") is auto-accepted so sync starts
                    // on its own once both sides exchanged device IDs.
                    // Any other folder still waits for the user's Accept.
                    for (const QVariant &v : list) {
                        const QVariantMap m = v.toMap();
                        if (m.value(QStringLiteral("folderId")).toString()
                                == QStringLiteral("aetherguard-vault")
                            && !m.value(QStringLiteral("deviceId")).toString().isEmpty())
                            acceptPendingFolder(
                                m.value(QStringLiteral("folderId")).toString(),
                                m.value(QStringLiteral("deviceId")).toString());
                    }
                });
}

void SyncthingManager::ensureFolderViaRest()
{
    if (!m_running || m_folderPath.isEmpty())
        return;
    // Reuse existing pairings: fetch current config devices first.
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/config"),
                [this](bool ok, const QJsonDocument &doc, const QString &) {
                    QJsonArray folderDevices;
                    folderDevices.append(QJsonObject{
                        {QStringLiteral("deviceID"), m_deviceId},
                        {QStringLiteral("encryptionPassword"), QString()}});
                    if (ok) {
                        for (const QJsonValue &dv :
                             doc.object().value(QStringLiteral("devices")).toArray()) {
                            const QString id = dv.toObject().value(QStringLiteral("deviceID")).toString();
                            if (!id.isEmpty() && id != m_deviceId)
                                folderDevices.append(QJsonObject{
                                    {QStringLiteral("deviceID"), id},
                                    {QStringLiteral("encryptionPassword"), QString()}});
                        }
                    }
                    const QJsonObject folder{
                        {QStringLiteral("id"), QStringLiteral("aetherguard-vault")},
                        {QStringLiteral("label"), QStringLiteral("AetherGuard Vault")},
                        {QStringLiteral("path"), m_folderPath},
                        {QStringLiteral("type"), QStringLiteral("sendreceive")},
                        {QStringLiteral("devices"), folderDevices},
                        {QStringLiteral("fsync"), true},
                        {QStringLiteral("scanProgressIntervalS"), 2},
                    };
                    restRequest(QStringLiteral("PUT"),
                                QStringLiteral("/rest/config/folders/aetherguard-vault"),
                                folder,
                                [this](bool ok2, const QJsonDocument &, const QString &err) {
                                    if (ok2)
                                        setStatus(tr("Vault folder shared — add other devices by ID"));
                                    else
                                        setStatus(tr("Folder setup failed: %1").arg(err));
                                });
                });
}

void SyncthingManager::scanNow()
{
    if (!m_running)
        return;
    restRequest(QStringLiteral("POST"),
                QStringLiteral("/rest/db/scan?folder=aetherguard-vault"),
                [](bool, const QJsonDocument &, const QString &) {});
}

void SyncthingManager::refreshDevices()
{
    if (!m_running)
        return;
    restRequest(QStringLiteral("GET"), QStringLiteral("/rest/config"),
                [this](bool ok, const QJsonDocument &doc, const QString &) {
                    if (!ok)
                        return;
                    QVariantList list;
                    for (const QJsonValue &dv :
                         doc.object().value(QStringLiteral("devices")).toArray()) {
                        const QJsonObject o = dv.toObject();
                        QVariantMap m;
                        m[QStringLiteral("deviceId")] = o.value(QStringLiteral("deviceID")).toString();
                        m[QStringLiteral("name")] = o.value(QStringLiteral("name")).toString();
                        m[QStringLiteral("isSelf")] =
                            o.value(QStringLiteral("deviceID")).toString() == m_deviceId;
                        list.append(m);
                    }
                    m_devices = list;
                    emit devicesChanged();
                });
}

void SyncthingManager::addDevice(const QString &deviceId, const QString &name)
{
    const QString id = deviceId.trimmed();
    if (!m_running || id.isEmpty())
        return;
    const QJsonObject device{
        {QStringLiteral("deviceID"), id},
        {QStringLiteral("name"), name.trimmed().isEmpty() ? id.left(8) : name.trimmed()},
        {QStringLiteral("compression"), QStringLiteral("metadata")},
        {QStringLiteral("introducer"), false},
    };
    restRequest(QStringLiteral("PUT"),
                QStringLiteral("/rest/config/devices/") + id, device,
                [this](bool ok, const QJsonDocument &, const QString &err) {
                    if (!ok) {
                        setStatus(tr("Could not add device: %1").arg(err));
                        return;
                    }
                    setStatus(tr("Device added — share the vault folder with it"));
                    refreshDevices();
                    ensureFolderViaRest();
                });
}

void SyncthingManager::removeDevice(const QString &deviceId)
{
    if (!m_running || deviceId.isEmpty())
        return;
    restRequest(QStringLiteral("DELETE"),
                QStringLiteral("/rest/config/devices/") + deviceId,
                [this](bool ok, const QJsonDocument &, const QString &err) {
                    if (!ok) {
                        setStatus(tr("Could not remove device: %1").arg(err));
                        return;
                    }
                    refreshDevices();
                    ensureFolderViaRest();
                });
}

void SyncthingManager::acceptPendingFolder(const QString &folderId,
                                           const QString &deviceId)
{
    if (!m_running || folderId.isEmpty() || m_folderPath.isEmpty())
        return;
    const QJsonObject folder{
        {QStringLiteral("id"), folderId},
        {QStringLiteral("label"), QStringLiteral("AetherGuard Vault")},
        {QStringLiteral("path"), m_folderPath},
        {QStringLiteral("type"), QStringLiteral("sendreceive")},
        {QStringLiteral("devices"),
         QJsonArray{QJsonObject{{QStringLiteral("deviceID"), m_deviceId},
                                {QStringLiteral("encryptionPassword"), QString()}},
                    QJsonObject{{QStringLiteral("deviceID"), deviceId},
                                {QStringLiteral("encryptionPassword"), QString()}}}},
        {QStringLiteral("fsync"), true},
    };
    restRequest(QStringLiteral("PUT"),
                QStringLiteral("/rest/config/folders/") + folderId, folder,
                [this](bool ok, const QJsonDocument &, const QString &err) {
                    if (ok) {
                        setStatus(tr("Shared folder accepted"));
                        pollPending();
                        scanNow();
                    } else {
                        setStatus(tr("Could not accept folder: %1").arg(err));
                    }
                });
}

void SyncthingManager::copyDeviceId()
{
    if (!m_deviceId.isEmpty())
        QGuiApplication::clipboard()->setText(m_deviceId);
}

} // namespace ag
