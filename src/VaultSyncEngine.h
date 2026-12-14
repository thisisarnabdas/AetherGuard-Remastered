#pragma once

// VaultSyncEngine — the built-in, peer-to-peer vault synchronisation engine.
//
// Replaces the previously bundled Syncthing daemon with a small native
// engine that lives entirely inside AetherGuard (QtNetwork + Botan only):
//
//  * Identity: a per-install ECDSA P-256 self-signed certificate. The
//    Device ID is SHA-256(cert DER) in canonical Syncthing form
//    (groups of 7 Base32 chars), exactly like Syncthing's.
//  * Discovery (zero-config, in priority order):
//      1. LAN broadcast beacons (UDP, custom port 22027)
//      2. Global discovery via the public Syncthing discovery servers
//         (HTTPS announce/query, certificate-pinned, spec "globaldisco-v3")
//      3. Relays via the public Syncthing relay pool (spec "relay-v1"):
//         protocol-mode TLS join + session invitations, then peer-to-peer
//         TLS *inside* the relayed byte stream (relays see only ciphertext)
//  * Transport: TLS (QSslSocket) with pinned peer certificates — a peer
//    is only ever accepted if its certificate hashes to a paired Device ID.
//  * Sync protocol (custom, framed): HELLO -> INDEX(hash,size,mtime) ->
//    DATA chunks for the single .agvault file. Newest mtime wins;
//    diverging content preserves a .conflict-<id>.agvault copy.
//    Both ends are always AetherGuard, so no BEP interop is required.
//
// The engine only ever moves the encrypted vault file between paired
// devices. It has no config of, and no interaction with, any system
// Syncthing instance; the discovery/relay *infrastructure* is used as a
// public rendezvous, exactly as stock Syncthing clients use it.

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHostAddress>
#include <QObject>
#include <QSettings>
#include <QSslConfiguration>
#include <QVariantList>

class QSslSocket;
class QSslServer;
class QTcpServer;
class QTcpSocket;
class QUdpSocket;
class QNetworkAccessManager;
class QTimer;
class QFileSystemWatcher;

namespace ag {

// Canonical Syncthing-style Device ID from a certificate (DER bytes):
// SHA-256 -> Base32 (no padding) -> 8 groups of 7 separated by '-'.
QString deviceIdFromCertDer(const QByteArray &der);
// SHA-256 hash (32B) <-> canonical Device ID string conversions.
QString deviceIdFromHash(const QByteArray &hash32);
QByteArray hashFromDeviceId(const QString &deviceId);

struct SyncIndex {
    QByteArray sha256; // 32 bytes, empty = unknown
    qint64 size = -1;
    qint64 mtimeSecs = 0;
};

enum class SyncDecision { InSync, Pull, Push, ConflictPull, ConflictPush };

// Pure decision logic (unit-tested): given local/peer indexes and the last
// agreed baseline hash, decide what to do on connect/change.
SyncDecision decideSync(const SyncIndex &local, const SyncIndex &peer,
                        const QByteArray &baselineSha);

class VaultSyncEngine final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool syncEnabled READ syncEnabled WRITE setSyncEnabled NOTIFY syncEnabledChanged)
    Q_PROPERTY(bool internetDiscovery READ internetDiscovery WRITE setInternetDiscovery NOTIFY internetDiscoveryChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString deviceId READ deviceId CONSTANT)
    Q_PROPERTY(QString listenAddress READ listenAddress NOTIFY runningChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QString vaultPath READ vaultPath NOTIFY vaultPathChanged)
    Q_PROPERTY(QString deviceName READ deviceName WRITE setDeviceName NOTIFY deviceNameChanged)

public:
    // identityDirOverride/listenPortOverride are for tests (two engines in
    // one process need separate identities, ports and settings stores).
    explicit VaultSyncEngine(QObject *parent = nullptr,
                             const QString &identityDirOverride = {},
                             int listenPortOverride = 0);
    ~VaultSyncEngine() override;

    bool available() const { return true; } // always available: in-tree
    bool running() const { return m_running; }
    bool syncEnabled() const { return m_enabled; }
    void setSyncEnabled(bool enabled);
    bool internetDiscovery() const { return m_internet; }
    void setInternetDiscovery(bool on);
    QString statusText() const { return m_statusText; }
    QString deviceId() const { return m_deviceId; }
    QString listenAddress() const;
    QVariantList devices() const { return m_devices; }
    QString vaultPath() const { return m_vaultPath; }
    QString deviceName() const;
    void setDeviceName(const QString &name);

    void setVaultPath(const QString &path);
    Q_INVOKABLE void startEngine();
    Q_INVOKABLE void stopEngine();
    Q_INVOKABLE void addDevice(const QString &deviceId, const QString &name);
    Q_INVOKABLE void removeDevice(const QString &deviceId);
    Q_INVOKABLE void copyDeviceId();
    Q_INVOKABLE void connectNow(); // (re)dial all paired peers immediately

signals:
    void runningChanged();
    void syncEnabledChanged();
    void internetDiscoveryChanged();
    void statusTextChanged();
    void devicesChanged();
    void vaultPathChanged();
    void deviceNameChanged();
    void vaultFileReplaced(); // local file was replaced by peer content

private:
    struct Peer {
        QString id;      // canonical Device ID
        QString name;
        QByteArray certSha256; // expected SHA-256 of peer cert DER (pin)
        QStringList addresses; // candidate "tcp://host:port" / "relay://..."
        QString lastSeenVia;
        bool connected = false;
    };
    struct Conn;

    QString identityDir() const;
    bool ensureIdentity(); // generates cert/key on first run
    QByteArray ownCertDer() const;

    void setStatus(const QString &s);
    void setRunning(bool r);
    void savePeers();
    void loadPeers();
    Peer *peerById(const QString &id);
    void upsertPeerAddress(const QString &id, const QString &address,
                           const QString &via);
    void emitDevices();

    SyncIndex currentIndex();
    void onLocalFileChanged();
    void announceIndexToAll();
    void maybeSyncWithPeer(const QString &peerId, const SyncIndex &peerIndex,
                           Conn *conn);

    // Discovery
    // Minimal HTTPS client over QSslSocket for global discovery: QNAM over
    // HTTP/2 does not reliably present client certificates, which the
    // discovery announce endpoint requires (403 without one).
    void httpsRequest(bool post, const QString &host,
                      const QString &pathWithQuery, const QByteArray &body,
                      std::function<void(int code,
                                         const QMap<QString, QString> &headers,
                                         const QByteArray &responseBody)> cb);
    void sendLanBeacons();
    void onLanBeacon(const QByteArray &data, const QHostAddress &from);
    void globalAnnounce();
    void globalQuery(const QString &deviceId);
    void fetchRelayPool();
    void joinRelays();
    void relayConnect(const QString &peerId); // temporary protocol mode

    // Connections
    void dialPeer(Peer &peer);
    void tryNextAddress(Conn *conn);
    void onTlsReady(Conn *conn);
    void handleMessage(Conn *conn, quint8 type, const QByteArray &payload);
    void sendFrame(Conn *conn, quint8 type, const QByteArray &payload);
    void closeConn(Conn *conn);
    void wireConn(Conn *conn, const QString &expectedPeerId);
    void announceIndexTo(Conn *conn);
    QSslConfiguration clientTlsConfig() const;
    QSslConfiguration serverTlsConfig() const;
    QSslSocket *startTlsForDescriptor(quintptr fd, const QString &peerId,
                                      bool serverSocket, const QString &via);
    void joinRelaySession(Conn *control, const QString &peerId,
                          const QByteArray &key, const QByteArray &addrBytes,
                          quint32 port, bool serverSocket);

    QString m_deviceId;
    QString m_identityDirOverride;
    QSettings *m_settings = nullptr;
    QByteArray m_certDer;
    QByteArray m_keyPem;
    QByteArray m_certPem;
    int m_listenPort = 0;

    bool m_enabled = true;
    bool m_internet = true;
    bool m_running = false;
    QString m_statusText;
    QString m_vaultPath;

    QList<Peer> m_peers;
    QVariantList m_devices;
    QByteArray m_baselineSha; // last agreed vault content hash
    SyncIndex m_localIndex;

    QSslServer *m_server = nullptr;
    QUdpSocket *m_udp = nullptr;
    QNetworkAccessManager *m_nam = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_beaconTimer = nullptr;
    QTimer *m_globalTimer = nullptr;
    QTimer *m_relayPingTimer = nullptr;
    QTimer *m_changeTimer = nullptr;
    QList<Conn *> m_conns;
    QStringList m_relayPool; // "relay://host:port?id=DEVICEID"
    QDateTime m_nextGlobalAnnounce;
    QDateTime m_nextGlobalQuery;
};

} // namespace ag
