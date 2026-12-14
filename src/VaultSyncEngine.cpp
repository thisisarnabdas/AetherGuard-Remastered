#include "VaultSyncEngine.h"

#include "Crypto.h"
#include "Totp.h"

#include <botan/ec_group.h>
#include <botan/system_rng.h>
#include <botan/ecdsa.h>
#include <botan/pkcs8.h>
#include <botan/x509self.h>

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlEngine>
#include <QSettings>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>
#include <QUrlQuery>

#include <array>
#include <memory>

namespace ag {
namespace {

constexpr quint32 kFrameMagic = 0x9E79BC40; // relay protocol magic
constexpr int kLanBeaconPort = 22027;

// Public Syncthing discovery infrastructure (certificate-pinned by
// Device ID). The legacy combined server and the current split
// announce/lookup servers use different certificates; accept either pin.
const QStringList kDiscoveryServerIds = {
    // discovery-lookup / discovery-announce-v4 (shared cluster cert)
    QStringLiteral("BPGU3UF-3NYZFFM-B7HA2O3-EOZCASL-XWLTWTU-PSGKHFA-LL7W5LE-5AESJAV"),
    // legacy combined discovery server
    QStringLiteral("LYXKCHX-VI3NYZR-ALCJBHF-WMZYSPK-QG6QJA3-MPFYMSO-U56GTUK-NA2MIAW"),
};
constexpr const char *kDiscoveryAnnounceHost = "discovery-announce-v4.syncthing.net";
constexpr const char *kDiscoveryLookupHost = "discovery-lookup.syncthing.net";
constexpr const char *kRelayPoolUrl = "https://relays.syncthing.net/endpoint";

// Message types for our sync framing (inside the TLS stream).
constexpr quint8 kMsgHello = 1;
constexpr quint8 kMsgIndex = 2;
constexpr quint8 kMsgGet = 3;
constexpr quint8 kMsgData = 4;
constexpr quint8 kMsgDone = 5;
constexpr quint8 kMsgPing = 6;
constexpr quint8 kMsgPong = 7;
constexpr quint8 kMsgAck = 8;

// Relay protocol message types (spec "relay-v1").
constexpr int kRelayPing = 0;
constexpr int kRelayPong = 1;
constexpr int kRelayJoinRelayRequest = 2;
constexpr int kRelayJoinSessionRequest = 3;
constexpr int kRelayResponse = 4;
constexpr int kRelayConnectRequest = 5;
constexpr int kRelaySessionInvitation = 6;

void putU32(QByteArray &out, quint32 v)
{
    out.append(char((v >> 24) & 0xFF));
    out.append(char((v >> 16) & 0xFF));
    out.append(char((v >> 8) & 0xFF));
    out.append(char(v & 0xFF));
}
void putU64(QByteArray &out, quint64 v)
{
    putU32(out, quint32(v >> 32));
    putU32(out, quint32(v & 0xFFFFFFFF));
}
void putU16(QByteArray &out, quint16 v)
{
    out.append(char((v >> 8) & 0xFF));
    out.append(char(v & 0xFF));
}
quint32 getU32(const QByteArray &b, int off)
{
    return (quint32(static_cast<unsigned char>(b.at(off))) << 24)
         | (quint32(static_cast<unsigned char>(b.at(off + 1))) << 16)
         | (quint32(static_cast<unsigned char>(b.at(off + 2))) << 8)
         | quint32(static_cast<unsigned char>(b.at(off + 3)));
}
quint64 getU64(const QByteArray &b, int off)
{
    return (quint64(getU32(b, off)) << 32) | getU32(b, off + 4);
}
quint16 getU16(const QByteArray &b, int off)
{
    return quint16((quint16(static_cast<unsigned char>(b.at(off))) << 8)
                   | static_cast<unsigned char>(b.at(off + 1)));
}

QByteArray readAllFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

bool writeFileAtomically(const QString &path, const QByteArray &data)
{
    const QString tmp = path + QStringLiteral(".tmp-sync");
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (f.write(data) != data.size()) {
        f.close();
        QFile::remove(tmp);
        return false;
    }
    f.close();
    if (QFile::exists(path))
        QFile::remove(path);
    return QFile::rename(tmp, path);
}

QByteArray relayFrame(int type, const QByteArray &body)
{
    QByteArray out;
    putU32(out, kFrameMagic);
    putU32(out, quint32(type));
    putU32(out, quint32(body.size()));
    out += body;
    return out;
}

int pickFreePort()
{
    QTcpServer probe;
    if (!probe.listen(QHostAddress::AnyIPv4, 0))
        return 22028;
    const int port = int(probe.serverPort());
    probe.close();
    return port;
}

} // namespace

namespace {
// Syncthing Device ID check digit (luhn32, see lib/protocol/luhn.go):
// over the Base32 alphabet, factor alternates 1,2 starting at 1.
QChar luhnCheckDigit(QStringView block)
{
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    int factor = 1;
    int sum = 0;
    for (const QChar c : block) {
        int cp = -1;
        const char ch = c.toLatin1();
        if (ch >= 'A' && ch <= 'Z')
            cp = ch - 'A';
        else if (ch >= '2' && ch <= '7')
            cp = ch - '2' + 26;
        if (cp < 0)
            return QChar{};
        int addend = factor * cp;
        factor = (factor == 2) ? 1 : 2;
        addend = (addend / 32) + (addend % 32);
        sum += addend;
    }
    const int check = (32 - (sum % 32)) % 32;
    return QLatin1Char(kAlphabet[check]);
}
} // namespace

QString deviceIdFromHash(const QByteArray &hash32)
{
    if (hash32.size() != 32)
        return {};
    // Canonical Syncthing form: base32(hash) = 52 chars, then a Luhn check
    // digit after every 13 chars (56 total), chunked into 7-char groups.
    QString enc = totp::base32Encode(
        {reinterpret_cast<const uint8_t *>(hash32.constData()), size_t(hash32.size())});
    enc.remove(QLatin1Char('='));
    if (enc.size() != 52)
        return {};
    QString withChecks;
    withChecks.reserve(56);
    for (int b = 0; b < 4; ++b) {
        const QString block = enc.sliced(b * 13, 13);
        withChecks += block;
        withChecks.append(luhnCheckDigit(block));
    }
    QString out;
    for (int i = 0; i < withChecks.size(); ++i) {
        if (i > 0 && i % 7 == 0)
            out.append(QLatin1Char('-'));
        out.append(withChecks.at(i));
    }
    return out;
}

QByteArray hashFromDeviceId(const QString &deviceId)
{
    QString clean = deviceId.trimmed().toUpper();
    clean.remove(QLatin1Char('-'));
    clean.remove(QLatin1Char(' '));
    // Syncthing's untypeoify: tolerate common OCR-ish substitutions.
    clean.replace(QLatin1Char('0'), QLatin1Char('O'));
    clean.replace(QLatin1Char('1'), QLatin1Char('I'));
    clean.replace(QLatin1Char('8'), QLatin1Char('B'));

    QString body = clean;
    if (body.size() == 56) {
        // New style: verify + strip the Luhn check digit every 14 chars.
        QString stripped;
        stripped.reserve(52);
        for (int b = 0; b < 4; ++b) {
            const QString block = body.sliced(b * 14, 13);
            const QChar check = luhnCheckDigit(block);
            if (check.isNull() || body.at(b * 14 + 13) != check)
                return {};
            stripped += block;
        }
        body = stripped;
    }
    if (body.size() != 52)
        return {};
    try {
        SecureBytes decoded = totp::base32Decode(body);
        if (decoded.size() < 32)
            return {};
        return QByteArray(reinterpret_cast<const char *>(decoded.data()), 32);
    } catch (...) {
        return {};
    }
}

QString deviceIdFromCertDer(const QByteArray &der)
{
    if (der.isEmpty())
        return {};
    return deviceIdFromHash(sha256({reinterpret_cast<const uint8_t *>(der.constData()),
                                     size_t(der.size())}));
}

SyncDecision decideSync(const SyncIndex &local, const SyncIndex &peer,
                        const QByteArray &baselineSha)
{
    const bool hasLocal = !local.sha256.isEmpty() && local.size > 0;
    const bool hasPeer = !peer.sha256.isEmpty() && peer.size > 0;
    if (!hasLocal && !hasPeer)
        return SyncDecision::InSync;
    if (hasLocal && hasPeer && local.sha256 == peer.sha256)
        return SyncDecision::InSync;
    if (!hasLocal)
        return SyncDecision::Pull;
    if (!hasPeer)
        return SyncDecision::Push;

    const bool localChanged = baselineSha.isEmpty() || local.sha256 != baselineSha;
    const bool peerChanged = baselineSha.isEmpty() || peer.sha256 != baselineSha;
    if (localChanged && peerChanged) {
        // Both sides diverged: newest mtime wins, loser is preserved.
        return local.mtimeSecs >= peer.mtimeSecs ? SyncDecision::ConflictPush
                                                  : SyncDecision::ConflictPull;
    }
    if (peerChanged)
        return SyncDecision::Pull;
    if (localChanged)
        return SyncDecision::Push;
    return SyncDecision::InSync;
}

// --- Connection state ---------------------------------------------------------

struct VaultSyncEngine::Conn {
    QSslSocket *ssl = nullptr;
    QString peerId;
    bool outgoing = false;
    QByteArray buffer;          // unframed remainder
    QByteArray incoming;        // file bytes being received
    bool expectingFile = false;
    QByteArray sentHash; // last file hash sent on this conn (dedup)
    QStringList pendingAddresses; // candidates to try (outgoing)
    int addressIndex = 0;
    QString via; // "LAN" | "Internet" | "Relay"
};

// --- Construction / identity ---------------------------------------------------

VaultSyncEngine::VaultSyncEngine(QObject *parent, const QString &identityDirOverride,
                                 int listenPortOverride)
    : QObject(parent), m_identityDirOverride(identityDirOverride)
{
    if (!identityDirOverride.isEmpty()) {
        QDir().mkpath(identityDirOverride);
        m_settings = new QSettings(identityDirOverride + QStringLiteral("/settings.ini"),
                                   QSettings::IniFormat, this);
    } else {
        m_settings = new QSettings(this);
    }
    m_enabled = m_settings->value(QStringLiteral("syncEngine/enabled"), true).toBool();
    m_internet = m_settings->value(QStringLiteral("syncEngine/internetDiscovery"), true).toBool();
    m_listenPort = listenPortOverride > 0
                       ? listenPortOverride
                       : m_settings->value(QStringLiteral("syncEngine/listenPort"), 0).toInt();
    if (m_listenPort == 0 && listenPortOverride == 0) {
        m_listenPort = pickFreePort();
        m_settings->setValue(QStringLiteral("syncEngine/listenPort"), m_listenPort);
    }
    m_baselineSha = QByteArray::fromHex(
        m_settings->value(QStringLiteral("syncEngine/baselineSha")).toByteArray());

    m_nam = new QNetworkAccessManager(this);
    m_server = new QSslServer(this);
    m_udp = new QUdpSocket(this);
    m_watcher = new QFileSystemWatcher(this);
    m_beaconTimer = new QTimer(this);
    m_globalTimer = new QTimer(this);
    m_relayPingTimer = new QTimer(this);
    m_changeTimer = new QTimer(this);
    m_changeTimer->setSingleShot(true);
    m_changeTimer->setInterval(800);

    m_beaconTimer->setInterval(20000);
    m_globalTimer->setInterval(60000);
    m_relayPingTimer->setInterval(25000);

    // QSslServer's default incomingConnection() starts the handshake but
    // never adds the socket to QTcpServer's pending list — so
    // nextPendingConnection() always returns nothing. Its
    // startedEncryptionHandshake(socket) signal is the intended hook.
    connect(m_server, &QSslServer::startedEncryptionHandshake, this,
            [this](QSslSocket *ssl) {
                auto *conn = new Conn{ssl, QString(), false, {}, {}, false, {}, {}, 0, {}};
                m_conns.append(conn);
                wireConn(conn, QString());
            });
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this,
            [this](const QString &) { m_changeTimer->start(); });
    connect(m_changeTimer, &QTimer::timeout, this,
            [this] { onLocalFileChanged(); });
    connect(m_beaconTimer, &QTimer::timeout, this, [this] { sendLanBeacons(); });
    connect(m_globalTimer, &QTimer::timeout, this, [this] {
        if (!m_running)
            return;
        if (m_internet && QDateTime::currentDateTimeUtc() >= m_nextGlobalAnnounce)
            globalAnnounce();
        for (const Peer &p : m_peers)
            if (!p.connected)
                globalQuery(p.id);
    });
    connect(m_udp, &QUdpSocket::readyRead, this, [this] {
        while (m_udp->hasPendingDatagrams()) {
            QByteArray data;
            data.resize(int(m_udp->pendingDatagramSize()));
            QHostAddress from;
            quint16 port = 0;
            m_udp->readDatagram(data.data(), data.size(), &from, &port);
            onLanBeacon(data, from);
        }
    });
    connect(m_relayPingTimer, &QTimer::timeout, this, [this] {
        // Relay control connections speak the relay protocol framing,
        // not our sync framing.
        for (Conn *c : m_conns) {
            if (c->ssl && c->via == QStringLiteral("RelayControl"))
                c->ssl->write(relayFrame(kRelayPing, {}));
        }
    });

    loadPeers();
    ensureIdentity();
    if (m_enabled)
        setStatus(tr("Sync ready — start the engine to connect"));
    else
        setStatus(tr("Sync disabled"));
}

VaultSyncEngine::~VaultSyncEngine()
{
    stopEngine();
}

QString VaultSyncEngine::identityDir() const
{
    if (!m_identityDirOverride.isEmpty())
        return m_identityDirOverride;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/sync-engine");
}

bool VaultSyncEngine::ensureIdentity()
{
    const QString dir = identityDir();
    QDir().mkpath(dir);
    const QString certPath = dir + QStringLiteral("/cert.pem");
    const QString keyPath = dir + QStringLiteral("/key.pem");

    auto loadFile = [](const QString &p) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly))
            return QByteArray{};
        return f.readAll();
    };

    m_certPem = loadFile(certPath);
    m_keyPem = loadFile(keyPath);
    if (m_certPem.isEmpty() || m_keyPem.isEmpty()) {
        try {
            Botan::RandomNumberGenerator &rng = Botan::system_rng();
            Botan::ECDSA_PrivateKey key(rng, Botan::EC_Group::from_name("secp256r1"));
            Botan::X509_Cert_Options opts(QStringLiteral("AetherGuard").toStdString());
            opts.add_ex_constraint(Botan::OID("1.3.6.1.5.5.7.3.1")); // serverAuth
            opts.add_ex_constraint(Botan::OID("1.3.6.1.5.5.7.3.2")); // clientAuth
            opts.add_constraints(Botan::Key_Constraints::DigitalSignature);
            const Botan::X509_Certificate cert =
                Botan::X509::create_self_signed_cert(opts, key, "SHA-256", rng);
            const std::vector<uint8_t> der = cert.BER_encode();
            const std::vector<uint8_t> keyDer = Botan::PKCS8::BER_encode(key, rng, "");
            m_certDer.assign(der.begin(), der.end());
            // Local PEM writer (Botan's public pem.h is slated to become
            // internal in Botan 4): Base64 wrapped at 64 columns.
            auto pemEncode = [](const char *label, const std::vector<uint8_t> &data) {
                const QByteArray b64 = QByteArray(
                                           reinterpret_cast<const char *>(data.data()),
                                           qsizetype(data.size()))
                                           .toBase64();
                QByteArray out = "-----BEGIN ";
                out += label;
                out += "-----\n";
                for (qsizetype i = 0; i < b64.size(); i += 64) {
                    out += b64.sliced(i, qMin(qsizetype(64), b64.size() - i));
                    out += '\n';
                }
                out += "-----END ";
                out += label;
                out += "-----\n";
                return out;
            };
            m_certPem = pemEncode("CERTIFICATE", der);
            m_keyPem = pemEncode("PRIVATE KEY", keyDer);

            QFile cf(certPath);
            if (!cf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            cf.write(m_certPem);
            cf.close();
            QFile kf(keyPath);
            if (!kf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            kf.write(m_keyPem);
            kf.close();
            kf.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        } catch (const std::exception &e) {
            qWarning("VaultSyncEngine: identity generation failed: %s", e.what());
            return false;
        }
    } else {
        const QList<QSslCertificate> certs = QSslCertificate::fromData(m_certPem);
        if (!certs.isEmpty())
            m_certDer = certs.first().toDer();
    }
    m_deviceId = deviceIdFromCertDer(m_certDer);
    return !m_deviceId.isEmpty();
}

QByteArray VaultSyncEngine::ownCertDer() const
{
    return m_certDer;
}

void VaultSyncEngine::setStatus(const QString &s)
{
    if (m_statusText != s) {
        m_statusText = s;
        emit statusTextChanged();
    }
}

void VaultSyncEngine::setRunning(bool r)
{
    if (m_running != r) {
        m_running = r;
        emit runningChanged();
    }
}

QString VaultSyncEngine::listenAddress() const
{
    return QStringLiteral("tcp://0.0.0.0:%1").arg(m_listenPort);
}

// --- Settings -------------------------------------------------------------------

void VaultSyncEngine::setSyncEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    m_settings->setValue(QStringLiteral("syncEngine/enabled"), enabled);
    emit syncEnabledChanged();
    if (enabled)
        startEngine();
    else
        stopEngine();
}

void VaultSyncEngine::setInternetDiscovery(bool on)
{
    if (m_internet == on)
        return;
    m_internet = on;
    m_settings->setValue(QStringLiteral("syncEngine/internetDiscovery"), on);
    emit internetDiscoveryChanged();
    if (on && m_running) {
        globalAnnounce();
        fetchRelayPool();
        for (const Peer &p : m_peers)
            if (!p.connected)
                globalQuery(p.id);
    }
}

QString VaultSyncEngine::deviceName() const
{
    QString name = m_settings->value(QStringLiteral("syncEngine/deviceName")).toString();
    if (name.trimmed().isEmpty()) {
        // QSysInfo::machineHostName() is unreliable on Android (often
        // empty); fall back to a stable, recognisable default. The user
        // can override it in the sync panel.
        name = QSysInfo::machineHostName();
#if defined(Q_OS_ANDROID)
        if (name.trimmed().isEmpty())
            name = QStringLiteral("Android device");
#endif
    }
    return name.left(64); // HELLO frame carries a u16 length; see setter
}

void VaultSyncEngine::setDeviceName(const QString &name)
{
    // The name travels in the HELLO frame as a length-prefixed UTF-8
    // string (u16 length; see also deviceName()) and in LAN beacons as
    // a '|'-separated field; keep it bounded and separator-free.
    QString clean = name.trimmed().left(64);
    clean.replace(QLatin1Char('|'), QLatin1Char('-'));
    clean.replace(QLatin1Char('\n'), QLatin1Char(' '));
    m_settings->setValue(QStringLiteral("syncEngine/deviceName"), clean);
    emit deviceNameChanged();
}

void VaultSyncEngine::setVaultPath(const QString &path)
{
    if (m_vaultPath == path)
        return;
    if (!m_vaultPath.isEmpty())
        m_watcher->removePath(m_vaultPath);
    m_vaultPath = path;
    emit vaultPathChanged();
    if (!path.isEmpty()) {
        m_watcher->addPath(path);
        m_localIndex = currentIndex();
        savePeers(); // baseline persisted below via settings in onLocalFileChanged
    }
}

void VaultSyncEngine::copyDeviceId()
{
    QGuiApplication::clipboard()->setText(m_deviceId);
}

// --- Peers store ------------------------------------------------------------------

void VaultSyncEngine::loadPeers()
{
    const QByteArray raw =
        m_settings->value(QStringLiteral("syncEngine/peers")).toByteArray();
    if (raw.isEmpty())
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        Peer p;
        p.id = o.value(QStringLiteral("id")).toString();
        p.name = o.value(QStringLiteral("name")).toString();
        for (const QJsonValue &a : o.value(QStringLiteral("addresses")).toArray())
            p.addresses.append(a.toString());
        p.lastSeenVia = o.value(QStringLiteral("via")).toString();
        if (!p.id.isEmpty() && p.id != m_deviceId)
            m_peers.append(p);
    }
}

void VaultSyncEngine::savePeers()
{
    QJsonArray arr;
    for (const Peer &p : m_peers) {
        QJsonArray addrs;
        for (const QString &a : p.addresses)
            addrs.append(a);
        arr.append(QJsonObject{
            {QStringLiteral("id"), p.id},
            {QStringLiteral("name"), p.name},
            {QStringLiteral("addresses"), addrs},
            {QStringLiteral("via"), p.lastSeenVia},
        });
    }
    m_settings->setValue(QStringLiteral("syncEngine/peers"),
                        QJsonDocument(arr).toJson(QJsonDocument::Compact));
    m_settings->setValue(QStringLiteral("syncEngine/baselineSha"),
                        m_baselineSha.toHex());
}

VaultSyncEngine::Peer *VaultSyncEngine::peerById(const QString &id)
{
    for (Peer &p : m_peers)
        if (p.id == id)
            return &p;
    return nullptr;
}

void VaultSyncEngine::upsertPeerAddress(const QString &id, const QString &address,
                                        const QString &via)
{
    Peer *p = peerById(id);
    if (!p || address.isEmpty())
        return;
    if (!p->addresses.contains(address))
        p->addresses.append(address);
    if (!via.isEmpty())
        p->lastSeenVia = via;
    savePeers();
    emitDevices();
}

void VaultSyncEngine::emitDevices()
{
    m_devices.clear();
    for (const Peer &p : m_peers) {
        QVariantMap m;
        m[QStringLiteral("deviceId")] = p.id;
        m[QStringLiteral("name")] = p.name.isEmpty() ? p.id.left(8) : p.name;
        m[QStringLiteral("via")] = p.lastSeenVia;
        m[QStringLiteral("connected")] = p.connected;
        m_devices.append(m);
    }
    emit devicesChanged();
}

void VaultSyncEngine::addDevice(const QString &deviceId, const QString &name)
{
    const QString id = deviceId.trimmed().toUpper();
    if (id.isEmpty() || id == m_deviceId || hashFromDeviceId(id).isEmpty())
        return;
    if (peerById(id)) {
        if (!name.trimmed().isEmpty()) {
            peerById(id)->name = name.trimmed();
            savePeers();
            emitDevices();
        }
        return;
    }
    Peer p;
    p.id = id;
    p.name = name.trimmed();
    m_peers.append(p);
    savePeers();
    emitDevices();
    setStatus(tr("Device added — connecting…"));
    if (m_running) {
        globalQuery(id);
        dialPeer(m_peers.last());
    }
}

void VaultSyncEngine::removeDevice(const QString &deviceId)
{
    for (int i = 0; i < m_peers.size(); ++i) {
        if (m_peers.at(i).id == deviceId) {
            m_peers.removeAt(i);
            break;
        }
    }
    savePeers();
    emitDevices();
}

// --- Engine lifecycle -------------------------------------------------------------

void VaultSyncEngine::startEngine()
{
    if (m_running || !m_enabled)
        return;
    if (!ensureIdentity()) {
        setStatus(tr("Could not initialise device identity"));
        return;
    }
    if (!QSslSocket::supportsSsl()) {
        // E.g. an Android build without bundled OpenSSL libs: TLS peer
        // sync/discovery cannot work, so say so instead of spinning.
        setStatus(tr("Sync unavailable: no TLS backend on this device"));
        return;
    }
    m_server->setSslConfiguration(serverTlsConfig());
    if (!m_server->listen(QHostAddress::AnyIPv4, quint16(m_listenPort))) {
        // Port busy (maybe our own previous instance's listener died with
        // it): pick a fresh one and persist.
        m_listenPort = pickFreePort();
        m_settings->setValue(QStringLiteral("syncEngine/listenPort"), m_listenPort);
        if (!m_server->listen(QHostAddress::AnyIPv4, quint16(m_listenPort))) {
            setStatus(tr("Could not start sync listener"));
            return;
        }
    }
    m_udp->bind(QHostAddress::AnyIPv4, kLanBeaconPort,
                QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint);

    setRunning(true);
    setStatus(tr("Sync running — looking for your devices…"));
    m_beaconTimer->start();
    m_globalTimer->start();
    m_relayPingTimer->start();
    sendLanBeacons();
    if (m_internet) {
        globalAnnounce();
        fetchRelayPool();
        for (const Peer &p : m_peers)
            globalQuery(p.id);
    }
    QTimer::singleShot(1500, this, [this] { connectNow(); });
}

void VaultSyncEngine::stopEngine()
{
    m_beaconTimer->stop();
    m_globalTimer->stop();
    m_relayPingTimer->stop();
    if (m_server->isListening())
        m_server->close();
    if (m_udp->isOpen())
        m_udp->close();
    const auto conns = m_conns;
    for (Conn *c : conns)
        closeConn(c);
    setRunning(false);
    if (m_enabled)
        setStatus(tr("Sync stopped"));
}

void VaultSyncEngine::connectNow()
{
    if (!m_running)
        return;
    for (Peer &p : m_peers)
        if (!p.connected)
            dialPeer(p);
}

SyncIndex VaultSyncEngine::currentIndex()
{
    SyncIndex idx;
    if (m_vaultPath.isEmpty() || !QFileInfo::exists(m_vaultPath))
        return idx;
    const QByteArray data = readAllFile(m_vaultPath);
    if (data.isEmpty())
        return idx;
    idx.sha256 = sha256({reinterpret_cast<const uint8_t *>(data.constData()),
                         size_t(data.size())});
    idx.size = data.size();
    idx.mtimeSecs = QFileInfo(m_vaultPath).lastModified().toSecsSinceEpoch();
    return idx;
}

void VaultSyncEngine::onLocalFileChanged()
{
    const SyncIndex idx = currentIndex();
    const bool changedByUs = !m_baselineSha.isEmpty() && idx.sha256 == m_baselineSha;
    m_localIndex = idx;
    m_watcher->addPath(m_vaultPath); // atomic rename drops the watch
    if (changedByUs)
        return; // our own sync write; already the agreed baseline
    if (idx.sha256.isEmpty())
        return;
    announceIndexToAll();
}

void VaultSyncEngine::announceIndexToAll()
{
    QByteArray payload;
    payload += m_localIndex.sha256;
    putU64(payload, quint64(qMax<qint64>(m_localIndex.size, 0)));
    putU64(payload, quint64(m_localIndex.mtimeSecs));
    for (Conn *c : m_conns)
        sendFrame(c, kMsgIndex, payload);
}

// --- LAN discovery ------------------------------------------------------------------

void VaultSyncEngine::sendLanBeacons()
{
    if (!m_running || m_udp->state() == QAbstractSocket::UnconnectedState)
        return;
    const QString msg = QStringLiteral("AGVT1|%1|%2|%3")
                            .arg(m_deviceId, deviceName(), QString::number(m_listenPort));
    const QByteArray bytes = msg.toUtf8();
    m_udp->writeDatagram(bytes, QHostAddress::Broadcast, kLanBeaconPort);
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        for (const QNetworkAddressEntry &e : iface.addressEntries()) {
            const QHostAddress b = e.broadcast();
            if (!b.isNull() && b != QHostAddress::Broadcast)
                m_udp->writeDatagram(bytes, b, kLanBeaconPort);
        }
    }
}

void VaultSyncEngine::onLanBeacon(const QByteArray &data, const QHostAddress &from)
{
    const QStringList parts = QString::fromUtf8(data).split(QLatin1Char('|'));
    if (parts.size() != 4 || parts.at(0) != QStringLiteral("AGVT1"))
        return;
    const QString id = parts.at(1).trimmed().toUpper();
    if (id.isEmpty() || id == m_deviceId)
        return;
    Peer *p = peerById(id);
    if (!p)
        return; // only paired devices are ever contacted
    const int port = parts.at(3).toInt();
    if (port <= 0)
        return;
    const QString addr = QStringLiteral("tcp://%1:%2").arg(from.toString()).arg(port);
    const bool changed = !p->addresses.contains(addr);
    upsertPeerAddress(id, addr, QStringLiteral("LAN"));
    if (p->name.isEmpty() && !parts.at(2).trimmed().isEmpty())
        p->name = parts.at(2).trimmed();
    if (changed && !p->connected)
        dialPeer(*p);
}

// --- Global discovery -------------------------------------------------------------

namespace {
// Sets the local certificate only when the PEM actually parses (instead
// of value(0)'s default-constructed empty certificate on parse failure).
void setLocalCert(QSslConfiguration &cfg, const QByteArray &pem)
{
    const QList<QSslCertificate> certs = QSslCertificate::fromData(pem);
    if (!certs.isEmpty())
        cfg.setLocalCertificate(certs.first());
}

QSslConfiguration pinnedServerConfig(const QByteArray &certPem,
                                     const QByteArray &keyPem,
                                     bool withClientCert)
{
    QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
    cfg.setPeerVerifyMode(QSslSocket::QueryPeer);
    if (withClientCert) {
        setLocalCert(cfg, certPem);
        cfg.setPrivateKey(QSslKey(keyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey));
    }
    return cfg;
}
} // namespace

void VaultSyncEngine::httpsRequest(
    bool post, const QString &host, const QString &pathWithQuery,
    const QByteArray &body,
    std::function<void(int, const QMap<QString, QString> &, const QByteArray &)> cb)
{
    auto *ssl = new QSslSocket(this);
    ssl->setSslConfiguration(pinnedServerConfig(m_certPem, m_keyPem, true));
    auto buf = std::make_shared<QByteArray>();
    auto done = std::make_shared<bool>(false);
    auto finish = [this, ssl, cb, done](int code,
                                       const QMap<QString, QString> &headers,
                                       const QByteArray &respBody) {
        if (*done)
            return;
        *done = true;
        ssl->disconnect();
        ssl->abort();
        ssl->deleteLater();
        if (cb)
            cb(code, headers, respBody);
    };
    connect(ssl, &QSslSocket::encrypted, this,
            [this, ssl, host, post, pathWithQuery, body, finish] {
        {
            const QString pinId = deviceIdFromCertDer(ssl->peerCertificate().toDer());
            if (!kDiscoveryServerIds.contains(pinId)) {
                finish(-1, {}, {});
                return;
            }
        }
        QByteArray req = (post ? "POST " : "GET ") + pathWithQuery.toUtf8()
                         + " HTTP/1.1\r\nHost: " + host.toUtf8() + "\r\n"
                           "User-Agent: AetherGuard\r\nConnection: close\r\n";
        if (post) {
            req += "Content-Type: application/json\r\nContent-Length: "
                   + QByteArray::number(body.size()) + "\r\n";
        }
        req += "\r\n";
        req += body;
        ssl->write(req);
    });
    connect(ssl, &QSslSocket::readyRead, this, [ssl, buf, finish, post] {
        *buf += ssl->readAll();
        const qsizetype headEnd = buf->indexOf("\r\n\r\n");
        if (headEnd < 0)
            return;
        const QString headText =
            QString::fromUtf8(buf->sliced(0, headEnd));
        const QStringList lines = headText.split(QStringLiteral("\r\n"));
        if (lines.isEmpty())
            return;
        const QStringList statusParts = lines.at(0).split(QLatin1Char(' '));
        if (statusParts.size() < 2)
            return;
        const int code = statusParts.at(1).toInt();
        QMap<QString, QString> headers;
        for (int i = 1; i < lines.size(); ++i) {
            const int colon = lines.at(i).indexOf(QLatin1Char(':'));
            if (colon > 0) {
                headers.insert(lines.at(i).sliced(0, colon).trimmed().toLower(),
                               lines.at(i).sliced(colon + 1).trimmed());
            }
        }
        QByteArray rest = buf->sliced(headEnd + 4);
        if (headers.value(QStringLiteral("transfer-encoding"))
                .contains(QStringLiteral("chunked"))) {
            // Minimal chunked decoding (discovery responses are tiny JSON).
            QByteArray decoded;
            qsizetype off = 0;
            while (off < rest.size()) {
                const qsizetype lineEnd = rest.indexOf("\r\n", off);
                if (lineEnd < 0)
                    break;
                const int chunkSize = QString::fromUtf8(
                                          rest.sliced(off, lineEnd - off))
                                          .trimmed()
                                          .toInt(nullptr, 16);
                if (chunkSize <= 0)
                    break;
                if (rest.size() < lineEnd + 2 + chunkSize)
                    break; // incomplete chunk; wait for more (or disconnect)
                decoded += rest.sliced(lineEnd + 2, chunkSize);
                off = lineEnd + 2 + chunkSize + 2;
            }
            if (decoded.size() == rest.size() || buf->size() > headEnd + 4096)
                finish(code, headers, decoded);
            return;
        }
        const int contentLength =
            headers.value(QStringLiteral("content-length")).toInt();
        if (rest.size() >= contentLength)
            finish(code, headers, rest.sliced(0, contentLength));
    });
    connect(ssl, &QAbstractSocket::disconnected, this, [ssl, buf, finish] {
        // Connection-close terminated responses without Content-Length.
        const qsizetype headEnd = buf->indexOf("\r\n\r\n");
        if (headEnd >= 0) {
            const QString headText = QString::fromUtf8(buf->sliced(0, headEnd));
            const QStringList lines = headText.split(QStringLiteral("\r\n"));
            QMap<QString, QString> headers;
            for (int i = 1; i < lines.size(); ++i) {
                const int colon = lines.at(i).indexOf(QLatin1Char(':'));
                if (colon > 0)
                    headers.insert(lines.at(i).sliced(0, colon).trimmed().toLower(),
                                   lines.at(i).sliced(colon + 1).trimmed());
            }
            const int code = lines.isEmpty()
                                 ? -1
                                 : lines.at(0).split(QLatin1Char(' ')).value(1).toInt();
            finish(code, headers, buf->sliced(headEnd + 4));
            return;
        }
        finish(-1, {}, {});
    });
    connect(ssl, &QAbstractSocket::errorOccurred, this,
            [ssl, finish](QAbstractSocket::SocketError) {
                (void)ssl;
                finish(-1, {}, {});
            });
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(15000);
    connect(timer, &QTimer::timeout, this, [finish] { finish(-1, {}, {}); });
    timer->start();
    connect(ssl, &QSslSocket::destroyed, timer, &QObject::deleteLater);
    ssl->connectToHostEncrypted(host, 443);
}

void VaultSyncEngine::globalAnnounce()
{
    if (!m_internet || !m_running)
        return;
    m_nextGlobalAnnounce = QDateTime::currentDateTimeUtc().addSecs(1800);
    QStringList addrs;
    addrs.append(QStringLiteral("tcp://0.0.0.0:%1").arg(m_listenPort));
    for (const QString &r : m_relayPool)
        addrs.append(r);
    QJsonObject body;
    QJsonArray arr;
    for (const QString &a : addrs)
        arr.append(a);
    body[QStringLiteral("addresses")] = arr;

    httpsRequest(true, QString::fromLatin1(kDiscoveryAnnounceHost),
                 QStringLiteral("/v2/"),
                 QJsonDocument(body).toJson(QJsonDocument::Compact),
                 [this](int code, const QMap<QString, QString> &headers,
                        const QByteArray &) {
        const int reannounce =
            headers.value(QStringLiteral("reannounce-after")).toInt();
        if (reannounce > 0)
            m_nextGlobalAnnounce =
                QDateTime::currentDateTimeUtc().addSecs(reannounce);
        if (code == 429) {
            const int secs =
                headers.value(QStringLiteral("retry-after")).toInt();
            m_nextGlobalAnnounce =
                QDateTime::currentDateTimeUtc().addSecs(secs > 0 ? secs : 600);
        }
    });
}

void VaultSyncEngine::globalQuery(const QString &deviceId)
{
    if (!m_internet || !m_running)
        return;
    httpsRequest(false, QString::fromLatin1(kDiscoveryLookupHost),
                 QStringLiteral("/v2/?device=") + deviceId, {},
                 [this, deviceId](int code,
                                  const QMap<QString, QString> &,
                                  const QByteArray &respBody) {
        if (code != 200)
            return;
        const QJsonDocument doc = QJsonDocument::fromJson(respBody);
        const QJsonArray addrs =
            doc.object().value(QStringLiteral("addresses")).toArray();
        for (const QJsonValue &a : addrs) {
            const QString addr = a.toString();
            if (addr.startsWith(QStringLiteral("tcp://")))
                upsertPeerAddress(deviceId, addr, QStringLiteral("Internet"));
            else if (addr.startsWith(QStringLiteral("relay://")))
                upsertPeerAddress(deviceId, addr, QStringLiteral("Relay"));
        }
        if (Peer *p = peerById(deviceId); p && !p->connected)
            dialPeer(*p);
    });
}

// --- Relays -------------------------------------------------------------------------

void VaultSyncEngine::fetchRelayPool()
{
    if (!m_internet || !m_running)
        return;
    QNetworkReply *reply = m_nam->get(QNetworkRequest(QUrl(QString::fromLatin1(kRelayPoolUrl))));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            m_relayPool.clear();
            for (const QJsonValue &v : doc.object().value(QStringLiteral("relays")).toArray())
                m_relayPool.append(v.toObject().value(QStringLiteral("url")).toString());
            joinRelays();
        }
        reply->deleteLater();
    });
}

void VaultSyncEngine::joinRelays()
{
    // Join up to two relays (permanent protocol mode). Connections are
    // tracked as Conn objects with via="RelayControl"; their framing is
    // the relay protocol, NOT our sync framing — handled separately in
    // the readyRead dispatch by via.
    int joined = 0;
    for (Conn *c : m_conns)
        if (c->via == QStringLiteral("RelayControl"))
            ++joined;
    for (const QString &relayUrl : m_relayPool) {
        if (joined >= 2)
            break;
        const QUrl u(relayUrl);
        const QString relayId = QUrlQuery(u).queryItemValue(QStringLiteral("id"));
        bool already = false;
        for (Conn *c : m_conns)
            if (c->via == QStringLiteral("RelayControl") && c->peerId == relayId)
                already = true;
        if (already)
            continue;
        auto *ssl = new QSslSocket(this);
        QSslConfiguration cfg = pinnedServerConfig(m_certPem, m_keyPem, true);
        ssl->setSslConfiguration(cfg);
        auto *conn = new Conn{ssl, relayId, true, {}, {}, false, {}, {}, 0,
                              QStringLiteral("Relay")};
        conn->via = QStringLiteral("RelayControl");
        m_conns.append(conn);
        connect(ssl, &QSslSocket::encrypted, this, [this, conn, ssl, relayId] {
            if (deviceIdFromCertDer(ssl->peerCertificate().toDer()) != relayId) {
                closeConn(conn);
                return;
            }
            ssl->write(relayFrame(kRelayJoinRelayRequest, {}));
        });
        connect(ssl, &QSslSocket::readyRead, this, [this, conn, ssl] {
            conn->buffer += ssl->readAll();
            while (conn->buffer.size() >= 12) {
                const quint32 magic = getU32(conn->buffer, 0);
                const quint32 type = getU32(conn->buffer, 4);
                const quint32 len = getU32(conn->buffer, 8);
                if (magic != kFrameMagic || len > (16u << 20)) {
                    closeConn(conn);
                    return;
                }
                if (quint32(conn->buffer.size()) < 12u + len)
                    break;
                const QByteArray body = conn->buffer.sliced(12, int(len));
                conn->buffer.remove(0, int(12 + len));
                if (int(type) == kRelayPong) {
                    // keepalive handled
                } else if (int(type) == kRelayResponse) {
                    // code 0 = joined successfully; nothing else needed
                } else if (int(type) == kRelaySessionInvitation) {
                    // Parse: len+From(32) len+Key len+Address port bool
                    int off = 0;
                    auto takeSized = [&body](int &o) -> QByteArray {
                        if (o + 4 > body.size())
                            return {};
                        const quint32 n = getU32(body, o);
                        o += 4;
                        if (o + int(n) > body.size())
                            return {};
                        QByteArray r = body.sliced(o, int(n));
                        o += int(n);
                        return r;
                    };
                    const QByteArray fromHash = takeSized(off);
                    const QByteArray key = takeSized(off);
                    const QByteArray addr = takeSized(off);
                    quint32 port = 0;
                    bool serverSocket = false;
                    if (off + 4 <= body.size()) {
                        port = getU32(body, off);
                        off += 4;
                    }
                    if (off < body.size())
                        serverSocket = body.at(off) != 0;
                    const QString fromId = deviceIdFromHash(fromHash);
                    joinRelaySession(conn, fromId, key, addr, port, serverSocket);
                }
            }
        });
        connect(ssl, &QAbstractSocket::disconnected, this, [this, conn] {
            closeConn(conn);
        });
        ssl->connectToHostEncrypted(u.host(), quint16(u.port(22067)));
        ++joined;
    }
}

void VaultSyncEngine::joinRelaySession(Conn * /*control*/, const QString &peerId,
                                       const QByteArray &key, const QByteArray &addrBytes,
                                       quint32 port, bool serverSocket)
{
    QHostAddress host;
    if (addrBytes.size() == 4 || addrBytes.size() == 16)
        host = QHostAddress(addrBytes);
    if (host.isNull()) {
        // Fall back to the relay host we joined through (first pool entry).
        if (!m_relayPool.isEmpty())
            host = QHostAddress(QUrl(m_relayPool.first()).host());
    }
    if (host.isNull() || port == 0)
        return;
    auto *tcp = new QTcpSocket(this);
    connect(tcp, &QTcpSocket::connected, this, [this, tcp, key, peerId, serverSocket] {
        QByteArray body;
        putU32(body, quint32(key.size()));
        body += key;
        tcp->write(relayFrame(kRelayJoinSessionRequest, body));
        // Read exactly one response frame, then wrap socket in TLS.
        // NOTE: buffer is heap-shared — the readyRead lambda outlives
        // this stack frame.
        auto buf = std::make_shared<QByteArray>();
        connect(tcp, &QTcpSocket::readyRead, this,
                [this, tcp, buf, peerId, serverSocket] {
            *buf += tcp->readAll();
            if (buf->size() < 12)
                return;
            if (getU32(*buf, 0) != kFrameMagic)
                return;
            const quint32 len = getU32(*buf, 8);
            if (quint32(buf->size()) < 12u + len)
                return;
            disconnect(tcp, &QTcpSocket::readyRead, this, nullptr);
            int code = -1;
            if (len >= 4)
                code = int(getU32(*buf, 12));
            const quintptr fd = tcp->socketDescriptor();
            tcp->setParent(nullptr);
            QSslSocket *sslSock = nullptr;
            if (code == 0) {
                sslSock = startTlsForDescriptor(fd, peerId, serverSocket,
                                                QStringLiteral("Relay"));
            }
            if (sslSock) {
                // Keep the plain socket object alive as a child of the SSL
                // socket (deleting it would close the shared descriptor).
                tcp->setParent(sslSock);
            } else {
                delete tcp;
            }
        });
        connect(tcp, &QAbstractSocket::disconnected, this, [tcp] { tcp->deleteLater(); });
    });
    tcp->connectToHost(host, quint16(port));
}

void VaultSyncEngine::relayConnect(const QString &peerId)
{
    // Temporary protocol mode on a fresh relay connection.
    if (m_relayPool.isEmpty())
        return;
    const QUrl u(m_relayPool.first());
    auto *ssl = new QSslSocket(this);
    QSslConfiguration cfg = pinnedServerConfig(m_certPem, m_keyPem, true);
    ssl->setSslConfiguration(cfg);
    connect(ssl, &QSslSocket::encrypted, this, [this, ssl, peerId] {
        QByteArray body;
        const QByteArray idHash = hashFromDeviceId(peerId);
        putU32(body, quint32(idHash.size()));
        body += idHash;
        ssl->write(relayFrame(kRelayConnectRequest, body));
        auto buf = std::make_shared<QByteArray>();
        connect(ssl, &QSslSocket::readyRead, this,
                [this, ssl, buf, peerId] {
            *buf += ssl->readAll();
            if (buf->size() < 12)
                return;
            if (getU32(*buf, 0) != kFrameMagic)
                return;
            const quint32 type = getU32(*buf, 4);
            if (type == quint32(kRelaySessionInvitation)) {
                const quint32 len = getU32(*buf, 8);
                if (quint32(buf->size()) < 12u + len)
                    return;
                const QByteArray body = buf->sliced(12, int(len));
                int off = 0;
                auto takeSized = [&body](int &o) -> QByteArray {
                    if (o + 4 > body.size())
                        return {};
                    const quint32 n = getU32(body, o);
                    o += 4;
                    if (o + int(n) > body.size())
                        return {};
                    QByteArray r = body.sliced(o, int(n));
                    o += int(n);
                    return r;
                };
                const QByteArray fromHash = takeSized(off);
                const QByteArray key = takeSized(off);
                const QByteArray addr = takeSized(off);
                quint32 port = 0;
                bool serverSocket = false;
                if (off + 4 <= body.size()) {
                    port = getU32(body, off);
                    off += 4;
                }
                if (off < body.size())
                    serverSocket = body.at(off) != 0;
                ssl->disconnect();
                ssl->deleteLater();
                joinRelaySession(nullptr, deviceIdFromHash(fromHash), key, addr,
                                 port, serverSocket);
            }
        });
    });
    ssl->connectToHostEncrypted(u.host(), quint16(u.port(22067)));
}

// --- Connections ------------------------------------------------------------------

QSslConfiguration VaultSyncEngine::clientTlsConfig() const
{
    QSslConfiguration cfg;
    cfg.setProtocol(QSsl::TlsV1_2OrLater);
    cfg.setPeerVerifyMode(QSslSocket::QueryPeer);
    setLocalCert(cfg, m_certPem);
    cfg.setPrivateKey(QSslKey(m_keyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey));
    return cfg;
}

QSslConfiguration VaultSyncEngine::serverTlsConfig() const
{
    QSslConfiguration cfg;
    cfg.setProtocol(QSsl::TlsV1_2OrLater);
    cfg.setPeerVerifyMode(QSslSocket::QueryPeer);
    setLocalCert(cfg, m_certPem);
    cfg.setPrivateKey(QSslKey(m_keyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey));
    return cfg;
}

QSslSocket *VaultSyncEngine::startTlsForDescriptor(quintptr fd, const QString &peerId,
                                                   bool serverSocket, const QString &via)
{
    auto *ssl = new QSslSocket(this);
    ssl->setSslConfiguration(serverSocket ? serverTlsConfig() : clientTlsConfig());
    auto *conn = new Conn{ssl, peerId, !serverSocket, {}, {}, false, {}, {}, 0, via};
    m_conns.append(conn);
    wireConn(conn, peerId);
    if (!ssl->setSocketDescriptor(fd)) {
        closeConn(conn);
        return nullptr;
    }
    if (serverSocket)
        ssl->startServerEncryption();
    else
        ssl->startClientEncryption();
    return ssl;
}

void VaultSyncEngine::wireConn(Conn *conn, const QString &expectedPeerId)
{
    QSslSocket *ssl = conn->ssl;
    connect(ssl, &QSslSocket::encrypted, this, [this, conn, ssl, expectedPeerId] {
        const QString pid = deviceIdFromCertDer(ssl->peerCertificate().toDer());
        Peer *p = pid.isEmpty() ? nullptr : peerById(pid);
        if (!p || (!expectedPeerId.isEmpty() && pid != expectedPeerId)) {
            closeConn(conn);
            return;
        }
        conn->peerId = pid;
        p->connected = true;
        emitDevices();
        // HELLO + INDEX (HELLO carries OUR id; the TLS cert pin verified
        // above is authoritative for the peer's identity)
        QByteArray hello;
        putU32(hello, 1);
        const QByteArray idBytes = m_deviceId.toUtf8();
        putU16(hello, quint16(idBytes.size()));
        hello += idBytes;
        const QString nm = deviceName();
        putU16(hello, quint16(nm.toUtf8().size()));
        hello += nm.toUtf8();
        sendFrame(conn, kMsgHello, hello);
        announceIndexTo(conn);
        setStatus(tr("Connected to %1").arg(p->name.isEmpty() ? pid.left(8) : p->name));
    });
    connect(ssl, &QSslSocket::readyRead, this, [this, conn, ssl] {
        conn->buffer += ssl->readAll();
        while (conn->buffer.size() >= 5) {
            const quint32 len = getU32(conn->buffer, 0);
            if (len < 1 || len > (256u << 20)) {
                closeConn(conn);
                return;
            }
            if (quint32(conn->buffer.size()) < 4u + len)
                break;
            const quint8 type = quint8(conn->buffer.at(4));
            const QByteArray payload = conn->buffer.sliced(5, int(len - 1));
            conn->buffer.remove(0, int(4 + len));
            handleMessage(conn, type, payload);
            if (!m_conns.contains(conn))
                return; // closed during handling
        }
    });
    connect(ssl, &QAbstractSocket::disconnected, this, [this, conn] {
        closeConn(conn);
    });
    connect(ssl, &QAbstractSocket::errorOccurred, this,
            [this, conn](QAbstractSocket::SocketError) {
                // Outgoing dial to a stale address: try the next candidate
                // instead of giving up on this peer entirely.
                if (!conn->ssl->isEncrypted()
                    && conn->addressIndex < conn->pendingAddresses.size()) {
                    tryNextAddress(conn);
                    return;
                }
                closeConn(conn);
            });
}

void VaultSyncEngine::announceIndexTo(Conn *conn)
{
    m_localIndex = currentIndex();
    QByteArray payload;
    payload += m_localIndex.sha256.isEmpty() ? QByteArray(32, '\0') : m_localIndex.sha256;
    putU64(payload, quint64(qMax<qint64>(m_localIndex.size, 0)));
    putU64(payload, quint64(m_localIndex.mtimeSecs));
    sendFrame(conn, kMsgIndex, payload);
}

void VaultSyncEngine::dialPeer(Peer &peer)
{
    if (!m_running || peer.connected)
        return;
    for (Conn *c : m_conns)
        if (c->peerId == peer.id)
            return;
    // Relay candidates first if present (they work through NAT), else TCP.
    QStringList tcpAddrs;
    QStringList relayAddrs;
    for (const QString &a : peer.addresses) {
        if (a.startsWith(QStringLiteral("relay://")))
            relayAddrs.append(a);
        else
            tcpAddrs.append(a);
    }
    if (!tcpAddrs.isEmpty()) {
        auto *ssl = new QSslSocket(this);
        ssl->setSslConfiguration(clientTlsConfig());
        auto *conn = new Conn{ssl, peer.id, true, {}, {}, false, {}, tcpAddrs, 0,
                              QStringLiteral("Internet")};
        m_conns.append(conn);
        wireConn(conn, peer.id);
        tryNextAddress(conn);
        return;
    }
    if (!relayAddrs.isEmpty() && m_internet) {
        // We have a relay invitation address for this peer from discovery;
        // the reliable path is ConnectRequest on a joined relay.
        relayConnect(peer.id);
    }
}

void VaultSyncEngine::tryNextAddress(Conn *conn)
{
    if (conn->addressIndex >= conn->pendingAddresses.size()) {
        closeConn(conn);
        return;
    }
    const QString addr = conn->pendingAddresses.at(conn->addressIndex++);
    const QUrl u(addr);
    const QString host = u.host();
    const quint16 port = quint16(u.port(m_listenPort));
    if (conn->ssl->state() != QAbstractSocket::UnconnectedState)
        conn->ssl->abort();
    conn->ssl->connectToHostEncrypted(host, port);
}

void VaultSyncEngine::sendFrame(Conn *conn, quint8 type, const QByteArray &payload)
{
    if (!conn || !conn->ssl)
        return;
    QByteArray frame;
    putU32(frame, quint32(1 + payload.size()));
    frame.append(char(type));
    frame += payload;
    conn->ssl->write(frame);
}

void VaultSyncEngine::closeConn(Conn *conn)
{
    if (!m_conns.contains(conn))
        return;
    m_conns.removeAll(conn);
    if (conn->ssl) {
        conn->ssl->disconnect();
        conn->ssl->deleteLater();
    }
    if (Peer *p = peerById(conn->peerId)) {
        p->connected = false;
        emitDevices();
    }
    delete conn;
}

void VaultSyncEngine::handleMessage(Conn *conn, quint8 type, const QByteArray &payload)
{
    switch (type) {
    case kMsgHello: {
        // Payload: proto u32, idLen u16, id, nameLen u16, name — the id in
        // the frame is informational; the TLS certificate pin (checked on
        // encrypted()) is authoritative.
        if (payload.size() < 6)
            return;
        const quint16 nameLenOff = 6 + getU16(payload, 4);
        if (nameLenOff + 2 <= payload.size()) {
            const quint16 nl = getU16(payload, nameLenOff);
            if (nameLenOff + 2 + nl <= payload.size()) {
                const QString name =
                    QString::fromUtf8(payload.sliced(nameLenOff + 2, nl));
                if (Peer *p = peerById(conn->peerId); p && p->name.isEmpty())
                    p->name = name;
            }
        }
        break;
    }
    case kMsgIndex: {
        if (payload.size() < 48)
            return;
        SyncIndex peer;
        peer.sha256 = payload.sliced(0, 32);
        if (peer.sha256 == QByteArray(32, '\0'))
            peer.sha256.clear();
        peer.size = qint64(getU64(payload, 32));
        peer.mtimeSecs = qint64(getU64(payload, 40));
        maybeSyncWithPeer(peer, conn);
        break;
    }
    case kMsgGet: {
        // Peer wants our vault file: stream it (once per hash per conn).
        const QByteArray data = readAllFile(m_vaultPath);
        if (data.isEmpty())
            return;
        const QByteArray hash = currentIndex().sha256;
        if (conn->sentHash == hash)
            break;
        conn->sentHash = hash;
        for (qsizetype off = 0; off < data.size(); off += 256 * 1024)
            sendFrame(conn, kMsgData,
                      data.sliced(off, qMin(qsizetype(256 * 1024), data.size() - off)));
        sendFrame(conn, kMsgDone, hash);
        break;
    }
    case kMsgData: {
        if (conn->expectingFile)
            conn->incoming += payload;
        break;
    }
    case kMsgDone: {
        if (!conn->expectingFile)
            return;
        conn->expectingFile = false;
        const QByteArray assembled = conn->incoming;
        conn->incoming.clear();
        const QByteArray hash = sha256({reinterpret_cast<const uint8_t *>(assembled.constData()),
                                         size_t(assembled.size())});
        if (payload.size() != 32 || hash != payload) {
            setStatus(tr("Sync transfer corrupted — will retry"));
            return;
        }
        const SyncIndex localNow = currentIndex();
        // Preserve a diverging local version as a conflict copy first.
        if (!localNow.sha256.isEmpty() && localNow.sha256 != hash
            && localNow.sha256 != m_baselineSha) {
            const QString conflict = m_vaultPath + QStringLiteral(".conflict-")
                                     + conn->peerId.left(8).toLower()
                                     + QStringLiteral(".agvault");
            QFile::copy(m_vaultPath, conflict);
        }
        if (writeFileAtomically(m_vaultPath, assembled)) {
            m_baselineSha = hash;
            m_settings->setValue(QStringLiteral("syncEngine/baselineSha"), hash.toHex());
            m_localIndex = currentIndex();
            m_watcher->addPath(m_vaultPath);
            emit vaultFileReplaced();
            sendFrame(conn, kMsgAck, hash);
            setStatus(tr("Vault updated from %1").arg(conn->peerId.left(8)));
        }
        break;
    }
    case kMsgAck: {
        if (payload.size() == 32) {
            m_baselineSha = payload;
            m_localIndex = currentIndex();
            m_settings->setValue(QStringLiteral("syncEngine/baselineSha"), payload.toHex());
        }
        break;
    }
    case kMsgPing:
        sendFrame(conn, kMsgPong, {});
        break;
    case kMsgPong:
        break;
    default:
        break;
    }
}

void VaultSyncEngine::maybeSyncWithPeer(const SyncIndex &peer, Conn *conn)
{
    m_localIndex = currentIndex();
    const SyncDecision decision = decideSync(m_localIndex, peer, m_baselineSha);
    switch (decision) {
    case SyncDecision::InSync:
        if (!peer.sha256.isEmpty())
            m_baselineSha = peer.sha256;
        m_settings->setValue(QStringLiteral("syncEngine/baselineSha"), m_baselineSha.toHex());
        break;
    case SyncDecision::Pull:
    case SyncDecision::ConflictPull:
        conn->expectingFile = true;
        conn->incoming.clear();
        sendFrame(conn, kMsgGet, {});
        break;
    case SyncDecision::Push:
    case SyncDecision::ConflictPush: {
        const QByteArray data = readAllFile(m_vaultPath);
        if (data.isEmpty() || conn->sentHash == m_localIndex.sha256)
            break;
        conn->sentHash = m_localIndex.sha256;
        conn->expectingFile = false;
        for (qsizetype off = 0; off < data.size(); off += 256 * 1024)
            sendFrame(conn, kMsgData,
                      data.sliced(off, qMin(qsizetype(256 * 1024), data.size() - off)));
        sendFrame(conn, kMsgDone, m_localIndex.sha256);
        break;
    }
    }
}

} // namespace ag
