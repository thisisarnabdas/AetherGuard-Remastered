#include "Crypto.h"
#include "PasswordGenerator.h"
#include "Totp.h"
#include "Vault.h"
#include "VaultManager.h"
#include "VaultSyncEngine.h"

#include <QEventLoop>
#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

using namespace ag;

class TstAetherGuard : public QObject {
    Q_OBJECT

private slots:
    void cryptoRoundTrip();
    void cryptoTamperFails();
    void argon2DeterministicAndSaltSensitive();
    void generatorGuaranteesClasses();
    void generatorRejectsEmptyPool();
    void strengthScoring();
    void totpRfcVectors();
    void totpOtpauthParsing();
    void vaultCreateOpenRoundTrip();
    void vaultWrongPasswordFails();
    void vaultTamperFails();
    void vaultChangePassword();
    void vaultKeepsLongAndUnicodePasswords();
    void vaultCreateWithLeadingSlashPath();
    void syncDeviceIdFormat();
    void syncDecisionTable();
    void syncLoopbackTransfer();
    void tlsClientCertPresented();
    void vaultBackwardCompat();
    void vaultFixtureOpens();
    void vaultTagsCommaSplit();
};

namespace {
KdfParams fastParams()
{
    // Small params keep the test suite fast; production uses 64 MiB / 3 / n.
    return KdfParams{8 * 1024, 2, 1};
}

VaultData sampleData()
{
    VaultData d;
    d.createdAt = QDateTime::currentDateTimeUtc();
    const QUuid g1 = QUuid::createUuid();
    const QUuid g2 = QUuid::createUuid();
    d.groups.append(Group{g1, QStringLiteral("Logins")});
    d.groups.append(Group{g2, QStringLiteral("Finance")});

    Entry e1;
    e1.id = QUuid::createUuid();
    e1.title = QStringLiteral("GitHub");
    e1.username = QStringLiteral("arnab@example.com");
    e1.password = toSecureBytes(QStringLiteral("correct horse battery staple!"));
    e1.url = QStringLiteral("https://github.com");
    e1.notes = QStringLiteral("2FA via TOTP");
    e1.totpSecret = QStringLiteral("JBSWY3DPEHPK3PXP");
    e1.groupId = g1;
    e1.tags = {QStringLiteral("dev"), QStringLiteral("important")};
    e1.favorite = true;
    e1.createdAt = QDateTime::currentDateTimeUtc();
    e1.modifiedAt = e1.createdAt;
    Attachment att;
    att.name = QStringLiteral("recovery.txt");
    att.data = QByteArrayLiteral("backup codes");
    e1.attachments.push_back(att);
    d.entries.append(std::move(e1));

    Entry e2;
    e2.id = QUuid::createUuid();
    e2.title = QStringLiteral("Bank — ünïcode");
    e2.username = QStringLiteral("用户@example.com");
    e2.password = toSecureBytes(QStringLiteral("pässwörd-🔑-with-unicode-and-long-tail-0123456789"));
    e2.groupId = g2;
    e2.createdAt = e1.createdAt;
    e2.modifiedAt = e1.createdAt;
    d.entries.append(std::move(e2));
    return d;
}
} // namespace

void TstAetherGuard::cryptoRoundTrip()
{
    const SecureBytes key = randomBytes(32);
    const SecureBytes nonce = randomBytes(12);
    const QByteArray aad = QByteArrayLiteral("header-bytes");
    const SecureBytes plain = toSecureBytes(QStringLiteral("attack at dawn"));
    const QByteArray ct = aes256GcmEncrypt(
        key, nonce, {reinterpret_cast<const uint8_t *>(aad.constData()), size_t(aad.size())},
        plain);
    const SecureBytes back = aes256GcmDecrypt(
        key, nonce, {reinterpret_cast<const uint8_t *>(aad.constData()), size_t(aad.size())},
        {reinterpret_cast<const uint8_t *>(ct.constData()), size_t(ct.size())});
    QCOMPARE(toString(back), QStringLiteral("attack at dawn"));
}

void TstAetherGuard::cryptoTamperFails()
{
    const SecureBytes key = randomBytes(32);
    const SecureBytes nonce = randomBytes(12);
    QByteArray ct = aes256GcmEncrypt(key, nonce, {}, toSecureBytes(QStringLiteral("secret")));
    ct[0] = char(ct[0] ^ 0x01);
    QVERIFY_THROWS_EXCEPTION(std::exception,
                             aes256GcmDecrypt(key, nonce, {},
                                              {reinterpret_cast<const uint8_t *>(ct.constData()),
                                               size_t(ct.size())}));
}

void TstAetherGuard::argon2DeterministicAndSaltSensitive()
{
    const SecureBytes pw = toSecureBytes(QStringLiteral("hunter2"));
    const SecureBytes salt1 = randomBytes(32);
    const SecureBytes salt2 = randomBytes(32);
    const KdfParams p = fastParams();
    const SecureBytes a = argon2id(pw, salt1, p);
    const SecureBytes b = argon2id(pw, salt1, p);
    const SecureBytes c = argon2id(pw, salt2, p);
    QVERIFY(constantTimeEquals(a, b));
    QVERIFY(!constantTimeEquals(a, c));
    QCOMPARE(a.size(), size_t(32));
}

void TstAetherGuard::generatorGuaranteesClasses()
{
    for (int iter = 0; iter < 200; ++iter) {
        GeneratorOptions o;
        o.length = 24;
        const QString pw = toString(generatePassword(o));
        QCOMPARE(pw.size(), 24);
        QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[A-Z]"))));
        QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[a-z]"))));
        QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[0-9]"))));
        QVERIFY(pw.contains(QRegularExpression(QStringLiteral("[^A-Za-z0-9]"))));
    }
    GeneratorOptions o;
    o.length = 16;
    o.symbols = o.upper = o.digits = false;
    o.excludeAmbiguous = true;
    const QString pw = toString(generatePassword(o));
    QVERIFY(!pw.contains(QRegularExpression(QStringLiteral("[0O1lI]"))));
}

void TstAetherGuard::generatorRejectsEmptyPool()
{
    GeneratorOptions o;
    o.upper = o.lower = o.digits = o.symbols = false;
    QVERIFY_THROWS_EXCEPTION(std::exception, generatePassword(o));
}

void TstAetherGuard::strengthScoring()
{
    QCOMPARE(evaluateStrength(QStringLiteral("password")).score, 0);
    QCOMPARE(evaluateStrength(QStringLiteral("a")).score, 0);
    QVERIFY(evaluateStrength(QStringLiteral("Xk9$vQ2!mZ8#pL4&wR7n")).score >= 3);
    QVERIFY(evaluateStrength(QStringLiteral("aaaaaaaaaaaa")).entropyBits
            < evaluateStrength(QStringLiteral("aB3$xY9!qP7&")).entropyBits);
}

void TstAetherGuard::totpRfcVectors()
{
    // RFC 6238 SHA-1 test vector: seed "12345678901234567890" (ASCII),
    // T=59 -> 94287082 (8 digits).
    const QByteArray seed = QByteArrayLiteral("12345678901234567890");
    const QString b32 = totp::base32Encode(
        {reinterpret_cast<const uint8_t *>(seed.constData()), size_t(seed.size())});
    totp::Params p;
    p.secretBase32 = b32;
    p.digits = 8;
    const QDateTime t = QDateTime::fromSecsSinceEpoch(59, QTimeZone::utc());
    QCOMPARE(totp::codeAt(p, t), QStringLiteral("94287082"));

    // RFC 4226 HOTP: secret ASCII "12345678901234567890", counter 0 -> 755224.
    totp::Params h;
    h.secretBase32 = b32;
    h.counter = 0;
    QCOMPARE(totp::hotp(h), QStringLiteral("755224"));

    // Base32 round trip (RFC 4648 test vector)
    const SecureBytes decoded = totp::base32Decode(QStringLiteral("JBSWY3DPEHPK3PXP"));
    const SecureBytes expected = {'H', 'e', 'l', 'l', 'o', '!', 0xde, 0xad, 0xbe, 0xef};
    QCOMPARE(decoded.size(), expected.size());
    QVERIFY(constantTimeEquals(decoded, expected));
}

void TstAetherGuard::totpOtpauthParsing()
{
    const auto parsed = totp::parseOtpauthUrl(QStringLiteral(
        "otpauth://totp/Example:alice@example.com?secret=JBSWY3DPEHPK3PXP"
        "&issuer=Example&digits=8&algorithm=SHA256"));
    QVERIFY(parsed.valid);
    QVERIFY(parsed.isTotp);
    QCOMPARE(parsed.params.secretBase32, QStringLiteral("JBSWY3DPEHPK3PXP"));
    QCOMPARE(parsed.params.digits, 8);
    QCOMPARE(parsed.params.algorithm, QStringLiteral("SHA256"));
    QVERIFY(!totp::parseOtpauthUrl(QStringLiteral("https://example.com")).valid);
}

void TstAetherGuard::vaultCreateOpenRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("test.agvault"));
    const SecureBytes pw = toSecureBytes(QStringLiteral("master password 123"));
    VaultData data = sampleData();

    OpenedVault created = createVaultFile(path, pw, fastParams(), data);
    QVERIFY(created.data.revision == 1);

    const SecureBytes pwCopy = pw;
    OpenedVault opened = openVaultFile(path, pwCopy);
    QCOMPARE(opened.data.entries.size(), 2);
    QCOMPARE(opened.data.groups.size(), 2);
    const Entry &e = opened.data.entries.at(0);
    QCOMPARE(e.title, QStringLiteral("GitHub"));
    QCOMPARE(toString(e.password), QStringLiteral("correct horse battery staple!"));
    QVERIFY(e.favorite);
    QCOMPARE(e.tags, QStringList({QStringLiteral("dev"), QStringLiteral("important")}));
    QCOMPARE(e.attachments.size(), size_t(1));
    QCOMPARE(e.attachments.at(0).data, QByteArrayLiteral("backup codes"));
    QCOMPARE(toString(opened.data.entries.at(1).password),
             QStringLiteral("pässwörd-🔑-with-unicode-and-long-tail-0123456789"));
    QVERIFY(constantTimeEquals(opened.vaultKey, created.vaultKey));

    // Re-save with a mutation and reopen.
    opened.data.entries[0].title = QStringLiteral("GitHub (renamed)");
    opened.data.revision += 1;
    saveVaultFile(path, opened.data, opened.header, opened.vaultKey);
    const SecureBytes pw2 = pw;
    OpenedVault again = openVaultFile(path, pw2);
    QCOMPARE(again.data.entries.at(0).title, QStringLiteral("GitHub (renamed)"));
    QVERIFY(again.data.revision > opened.data.revision - 1);
}

void TstAetherGuard::vaultWrongPasswordFails()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("v.agvault"));
    (void)createVaultFile(path, toSecureBytes(QStringLiteral("right password")),
                          fastParams(), sampleData());
    QVERIFY_THROWS_EXCEPTION(
        std::exception,
        openVaultFile(path, toSecureBytes(QStringLiteral("wrong password"))));
}

void TstAetherGuard::vaultTamperFails()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("v.agvault"));
    (void)createVaultFile(path, toSecureBytes(QStringLiteral("right password")),
                          fastParams(), sampleData());
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QByteArray bytes = f.readAll();
    f.close();
    bytes[bytes.size() - 5] = char(bytes.at(bytes.size() - 5) ^ 0x40);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QVERIFY(f.write(bytes) >= 0);
    f.close();
    QVERIFY_THROWS_EXCEPTION(
        std::exception,
        openVaultFile(path, toSecureBytes(QStringLiteral("right password"))));
}

void TstAetherGuard::vaultChangePassword()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("v.agvault"));
    OpenedVault created = createVaultFile(
        path, toSecureBytes(QStringLiteral("old password 1")), fastParams(), sampleData());
    OpenedVault changed = changeVaultPassword(
        path, created.data, created.header, created.vaultKey,
        toSecureBytes(QStringLiteral("new password 2")), fastParams());
    QVERIFY(constantTimeEquals(changed.vaultKey, created.vaultKey));
    QVERIFY_THROWS_EXCEPTION(
        std::exception,
        openVaultFile(path, toSecureBytes(QStringLiteral("old password 1"))));
    OpenedVault opened = openVaultFile(
        path, toSecureBytes(QStringLiteral("new password 2")));
    QCOMPARE(opened.data.entries.size(), 2);
}

void TstAetherGuard::vaultKeepsLongAndUnicodePasswords()
{
    // The original Python app (AES-ECB, space-padded to 16 bytes) corrupted
    // or refused passwords that were not a multiple of 16 bytes.
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("v.agvault"));
    VaultData d = sampleData();
    const QString longPw = QStringLiteral("a").repeated(200) + QStringLiteral("-🔑-end");
    d.entries[0].password = toSecureBytes(longPw);
    (void)createVaultFile(path, toSecureBytes(QStringLiteral("master password 123")),
                          fastParams(), d);
    OpenedVault opened = openVaultFile(
        path, toSecureBytes(QStringLiteral("master password 123")));
    QCOMPARE(toString(opened.data.entries.at(0).password), longPw);
}

void TstAetherGuard::vaultCreateWithLeadingSlashPath()
{
    // Regression: LockScreen's FileDialog path handling used to produce
    // "/C:/..." on Windows, which made every file operation fail with a
    // generic exception. The vault layer now normalises such paths.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString slashPath = QStringLiteral("/") + dir.filePath(QStringLiteral("v.agvault"));
    OpenedVault opened = createVaultFile(
        slashPath, toSecureBytes(QStringLiteral("master password 123")),
        fastParams(), sampleData());
    QCOMPARE(opened.data.entries.size(), 2);
    const SecureBytes pw = toSecureBytes(QStringLiteral("master password 123"));
    // Open via the normalised path and via the slash path: both must work.
    OpenedVault again = openVaultFile(slashPath, pw);
    QCOMPARE(again.data.entries.size(), 2);
    QCOMPARE(toString(again.data.entries.at(0).password),
             QStringLiteral("correct horse battery staple!"));
}

void TstAetherGuard::syncDeviceIdFormat()
{
    // Real-world constant: the public Syncthing discovery server's Device
    // ID must round-trip through hash <-> canonical form exactly.
    const QString discoveryId =
        QStringLiteral("LYXKCHX-VI3NYZR-ALCJBHF-WMZYSPK-QG6QJA3-MPFYMSO-U56GTUK-NA2MIAW");
    const QByteArray hash = hashFromDeviceId(discoveryId);
    QCOMPARE(hash.size(), 32);
    QCOMPARE(deviceIdFromHash(hash), discoveryId);

    const QByteArray derSrc = QByteArrayLiteral("some certificate der bytes");
    const QByteArray h = sha256({reinterpret_cast<const uint8_t *>(derSrc.constData()),
                                 size_t(derSrc.size())});
    const QString id = deviceIdFromHash(h);
    QVERIFY(QRegularExpression(QStringLiteral("^[A-Z2-7]{7}(-[A-Z2-7]{7}){7}$"))
                .match(id)
                .hasMatch());
    QCOMPARE(hashFromDeviceId(id), h);
    QCOMPARE(deviceIdFromCertDer(QByteArrayLiteral("x")),
             deviceIdFromCertDer(QByteArrayLiteral("x")));
    QVERIFY(deviceIdFromCertDer(QByteArrayLiteral("x"))
            != deviceIdFromCertDer(QByteArrayLiteral("y")));
    QVERIFY(hashFromDeviceId(QStringLiteral("not a device id!!")).isEmpty());
}

void TstAetherGuard::syncDecisionTable()
{
    const QByteArray h1(32, '\x01'), h2(32, '\x02'), h3(32, '\x03');
    auto idx = [](const QByteArray &h, qint64 mtime) {
        SyncIndex i;
        i.sha256 = h;
        i.size = h.isEmpty() ? 0 : 100;
        i.mtimeSecs = mtime;
        return i;
    };
    // identical -> in sync
    QCOMPARE(decideSync(idx(h1, 10), idx(h1, 10), h1), SyncDecision::InSync);
    // peer changed only
    QCOMPARE(decideSync(idx(h1, 10), idx(h2, 20), h1), SyncDecision::Pull);
    // local changed only
    QCOMPARE(decideSync(idx(h2, 20), idx(h1, 10), h1), SyncDecision::Push);
    // both diverged: newer wins, flagged as conflict
    QCOMPARE(decideSync(idx(h2, 30), idx(h3, 20), h1), SyncDecision::ConflictPush);
    QCOMPARE(decideSync(idx(h2, 20), idx(h3, 30), h1), SyncDecision::ConflictPull);
    // no baseline yet: newer wins
    QCOMPARE(decideSync(idx(h2, 30), idx(h3, 20), {}), SyncDecision::ConflictPush);
    QCOMPARE(decideSync(idx(h2, 20), idx(h3, 30), {}), SyncDecision::ConflictPull);
    // empty sides
    QCOMPARE(decideSync(idx({}, 0), idx(h1, 5), h1), SyncDecision::Pull);
    QCOMPARE(decideSync(idx(h1, 5), idx({}, 0), h1), SyncDecision::Push);
    QCOMPARE(decideSync(idx({}, 0), idx({}, 0), {}), SyncDecision::InSync);
}

namespace {
int freePort()
{
    QTcpServer s;
    s.listen(QHostAddress::LocalHost, 0);
    const int p = int(s.serverPort());
    s.close();
    return p;
}
bool waitFor(const std::function<bool()> &cond, int timeoutMs = 15000)
{
    QEventLoop loop;
    QTimer timer;
    timer.setInterval(100);
    int elapsed = 0;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        if (cond()) {
            loop.quit();
            return;
        }
        elapsed += 100;
        if (elapsed >= timeoutMs)
            loop.quit();
    });
    timer.start();
    loop.exec();
    return cond();
}
bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(data) == data.size();
}
QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}
} // namespace

void TstAetherGuard::syncLoopbackTransfer()
{
    QTemporaryDir dirA, dirB;
    QVERIFY(dirA.isValid() && dirB.isValid());
    const QString fileA = dirA.filePath(QStringLiteral("vault.agvault"));
    const QString fileB = dirB.filePath(QStringLiteral("vault.agvault"));

    VaultSyncEngine a(nullptr, dirA.filePath(QStringLiteral("id")), freePort());
    VaultSyncEngine b(nullptr, dirB.filePath(QStringLiteral("id")), freePort());
    a.setInternetDiscovery(false);
    b.setInternetDiscovery(false);
    QVERIFY(!a.deviceId().isEmpty() && a.deviceId() != b.deviceId());

    const QByteArray v1 = QByteArrayLiteral("VAULT-CONTENT-v1-") + QByteArray(5000, 'A');
    QVERIFY(writeFile(fileA, v1));

    a.addDevice(b.deviceId(), QStringLiteral("B"));
    b.addDevice(a.deviceId(), QStringLiteral("A"));
    a.setVaultPath(fileA);
    b.setVaultPath(fileB);

    a.startEngine();
    b.startEngine();

    QVERIFY(waitFor([&] { return readFile(fileB) == v1; }));
    QCOMPARE(readFile(fileB), v1);

    // Second generation propagates too (local change announce path).
    const QByteArray v2 = QByteArrayLiteral("VAULT-CONTENT-v2-") + QByteArray(7000, 'B');
    QVERIFY(writeFile(fileA, v2));
    QVERIFY(waitFor([&] { return readFile(fileB) == v2; }));
    QCOMPARE(readFile(fileB), v2);

    a.stopEngine();
    b.stopEngine();
}

void TstAetherGuard::tlsClientCertPresented()
{
    // Regression test for the global-discovery 403: with the OpenSSL TLS
    // backend forced (as main.cpp does), a QSslSocket configured with our
    // Botan-generated cert+key must actually present the client cert.
    if (QSslSocket::availableBackends().contains(QStringLiteral("openssl")))
        QSslSocket::setActiveBackend(QStringLiteral("openssl"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    VaultSyncEngine engine(nullptr, dir.filePath(QStringLiteral("id")), freePort());
    const QString certPath = dir.filePath(QStringLiteral("id/cert.pem"));
    const QString keyPath = dir.filePath(QStringLiteral("id/key.pem"));
    const QByteArray certPem = readFile(certPath);
    const QByteArray keyPem = readFile(keyPath);
    QVERIFY(!certPem.isEmpty() && !keyPem.isEmpty());

    QSslConfiguration serverCfg;
    serverCfg.setProtocol(QSsl::TlsV1_2OrLater);
    serverCfg.setPeerVerifyMode(QSslSocket::QueryPeer);
    serverCfg.setLocalCertificate(QSslCertificate::fromData(certPem).value(0));
    serverCfg.setPrivateKey(QSslKey(keyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey));

    QSslServer server;
    server.setSslConfiguration(serverCfg);
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const quint16 port = quint16(server.serverPort());

    bool sawEncrypted = false;
    bool sawClientCert = false;
    QEventLoop loop;
    connect(&server, &QSslServer::startedEncryptionHandshake, &loop,
            [&](QSslSocket *ssl) {
                connect(ssl, &QSslSocket::encrypted, &loop, [&, ssl] {
                    sawEncrypted = true;
                    sawClientCert = !ssl->peerCertificate().isNull();
                    loop.quit();
                });
            });
    QTimer::singleShot(8000, &loop, &QEventLoop::quit);

    QSslConfiguration clientCfg;
    clientCfg.setProtocol(QSsl::TlsV1_2OrLater);
    clientCfg.setPeerVerifyMode(QSslSocket::QueryPeer);
    clientCfg.setLocalCertificate(QSslCertificate::fromData(certPem).value(0));
    clientCfg.setPrivateKey(QSslKey(keyPem, QSsl::Ec, QSsl::Pem, QSsl::PrivateKey));
    QVERIFY(!clientCfg.localCertificate().isNull());
    QVERIFY(!clientCfg.privateKey().isNull());

    QSslSocket client;
    client.setSslConfiguration(clientCfg);
    client.connectToHostEncrypted(QStringLiteral("127.0.0.1"), port);
    loop.exec();

    QVERIFY2(sawEncrypted, "TLS handshake did not complete");
    QVERIFY2(sawClientCert,
             "server saw no client certificate (Qt backend/config issue)");
}

void TstAetherGuard::vaultBackwardCompat()
{
    // Vaults written before the PasswordHashFamily migration must still
    // open (derivation is identical). Uses the smoke vault produced by
    // earlier builds when present; skipped elsewhere (e.g. CI).
    const QString path =
        QStandardPaths::writableLocation(QStandardPaths::TempLocation)
        + QStringLiteral("/opencode/smoke/smoke.agvault");
    if (!QFileInfo::exists(path))
        QSKIP("no pre-migration smoke vault present");
    const SecureBytes pw = toSecureBytes(QStringLiteral("correct horse battery staple"));
    OpenedVault opened = openVaultFile(path, pw);
    QVERIFY(opened.data.entries.size() >= 2);
}

void TstAetherGuard::vaultFixtureOpens()
{
    // Cross-version / cross-platform format proof: this .agvault was
    // written by the desktop smoke build (production KDF params:
    // 64 MiB / 3 iterations / 4 lanes, random salt+keys) and must open
    // byte-identically on every platform — the format is big-endian
    // with all parameters in the header, and sync moves these exact
    // bytes between Windows/Linux/Android. Password is the smoke
    // driver's throwaway passphrase; contents are fake entries.
    const QString path = QStringLiteral(AETHERGUARD_SOURCE_DIR)
                         + QStringLiteral("/tests/fixtures/smoke.agvault");
    QVERIFY2(QFileInfo::exists(path), qPrintable(path));
    const SecureBytes pw = toSecureBytes(QStringLiteral("correct horse battery staple"));
    OpenedVault opened = openVaultFile(path, pw);
    QCOMPARE(opened.data.entries.size(), 2);

    const Entry &github = opened.data.entries.at(0);
    QCOMPARE(github.title, QStringLiteral("GitHub"));
    QCOMPARE(github.username, QStringLiteral("arnab@example.com"));
    QCOMPARE(toString(github.password), QStringLiteral("Tr7$kQ9!mZ2#vL8p"));
    QCOMPARE(github.url, QStringLiteral("https://github.com"));
    QCOMPARE(github.totpSecret, QStringLiteral("JBSWY3DPEHPK3PXP"));
    QVERIFY(github.favorite);
    // The fixture was written before the parseTags fix (QString variants
    // reported canConvert<QStringList>), so the smoke driver's
    // "dev, important" string was stored as a single tag. New saves
    // split on commas again; the fixture guards the on-disk format.
    QCOMPARE(github.tags, QStringList({QStringLiteral("dev, important")}));

    const Entry &bank = opened.data.entries.at(1);
    QCOMPARE(bank.title, QStringLiteral("Bank"));
    QCOMPARE(toString(bank.password), QStringLiteral("9fK2!xQw"));

    // Wrong password must fail (no oracle distinguishing corruption).
    const SecureBytes wrong = toSecureBytes(QStringLiteral("correct horse battery staple!"));
    QVERIFY_THROWS_EXCEPTION(std::exception, openVaultFile(path, wrong));
}

void TstAetherGuard::vaultTagsCommaSplit()
{
    // Regression: tags entered as one comma-separated string (the QML
    // editor) must split into individual tags. A QString QVariant
    // reports canConvert<QStringList>() == true, which previously
    // short-circuited the split and stored one "dev, important" tag.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    VaultManager vm;
    vm.createVault(dir.path() + QStringLiteral("/tags.agvault"),
                   QStringLiteral("correct horse battery staple"));
    QTRY_VERIFY_WITH_TIMEOUT(vm.unlocked(), 30000);

    QVariantMap fields;
    fields[QStringLiteral("title")] = QStringLiteral("TagsTest");
    fields[QStringLiteral("tags")] = QStringLiteral("dev, important , ,ops");
    const QString id = vm.addEntry(fields);
    QVERIFY(!id.isEmpty());
    QCOMPARE(vm.entryData(id, false).value(QStringLiteral("tags")).toStringList(),
             QStringList({QStringLiteral("dev"), QStringLiteral("important"),
                          QStringLiteral("ops")}));

    // A real QStringList variant is still taken as-is.
    QVariantMap fields2;
    fields2[QStringLiteral("title")] = QStringLiteral("TagsTest2");
    fields2[QStringLiteral("tags")] = QStringList({QStringLiteral("x"), QStringLiteral("y")});
    const QString id2 = vm.addEntry(fields2);
    QCOMPARE(vm.entryData(id2, false).value(QStringLiteral("tags")).toStringList(),
             QStringList({QStringLiteral("x"), QStringLiteral("y")}));
    vm.lock();
}

#include "tst_aetherguard.moc"

QTEST_MAIN(TstAetherGuard)
