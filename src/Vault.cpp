#include "Vault.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <array>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string_view>

#if defined(Q_OS_UNIX)
#include <unistd.h>
#endif

namespace ag {
namespace {

constexpr std::array<char, 8> kMagic = {'A', 'G', 'V', 'A', 'U', 'L', 'T', '1'};
constexpr uint32_t kFormatVersion = 1;
constexpr uint32_t kKdfArgon2id = 1;
constexpr std::string_view kCanary = "AETHERGUARD-VAULT";
constexpr size_t kKeyLen = 32;
constexpr size_t kSaltLen = 32;
constexpr size_t kNonceLen = 12;
constexpr size_t kWrappedLen = kKeyLen + 16; // ciphertext + GCM tag
// magic(8) + version/algo/mem/iter/par(20) + salt(32) + wrapNonce(12) + wrapped(48)
constexpr qsizetype kHeaderPrefixLen = 8 + 20 + 32 + 12 + 48;
constexpr qsizetype kHeaderLen = kHeaderPrefixLen + 12; // + payload nonce

[[noreturn]] void fail(const char *msg)
{
    throw std::runtime_error(msg);
}

// Tolerate "/C:/..." style paths (e.g. produced by naive file:// URL
// stripping in UI code): a leading slash before a drive letter is not a
// valid Windows path and makes every file operation fail.
QString normalizePath(QString p)
{
    if (p.size() >= 3 && p.at(0) == QLatin1Char('/')
        && p.at(2) == QLatin1Char(':')
        && ((p.at(1) >= QLatin1Char('A') && p.at(1) <= QLatin1Char('Z'))
            || (p.at(1) >= QLatin1Char('a') && p.at(1) <= QLatin1Char('z'))))
        p.remove(0, 1);
    return p;
}

// --- Big-endian binary writer/reader ---------------------------------------

class Writer {
public:
    void u8(uint8_t v) { m_buf.append(char(v)); }
    void u32(uint32_t v)
    {
        for (int i = 3; i >= 0; --i)
            m_buf.append(char((v >> (i * 8)) & 0xFF));
    }
    void u64(uint64_t v)
    {
        for (int i = 7; i >= 0; --i)
            m_buf.append(char((v >> (i * 8)) & 0xFF));
    }
    void i64(int64_t v) { u64(static_cast<uint64_t>(v)); }
    void boolean(bool v) { u8(v ? 1 : 0); }
    void raw(std::span<const uint8_t> b)
    {
        if (!b.empty())
            m_buf.append(reinterpret_cast<const char *>(b.data()),
                         static_cast<qsizetype>(b.size()));
    }
    void raw(const QByteArray &b) { m_buf += b; }
    void str(const QString &s)
    {
        const QByteArray utf8 = s.toUtf8();
        u32(static_cast<uint32_t>(utf8.size()));
        raw(utf8);
    }
    void bytes(std::span<const uint8_t> b)
    {
        u32(static_cast<uint32_t>(b.size()));
        raw(b);
    }
    void uuid(const QUuid &id)
    {
        const QByteArray b = id.toRfc4122(); // 16 bytes, endian-stable
        raw(b);
    }
    void dateTime(const QDateTime &dt)
    {
        boolean(dt.isValid());
        if (dt.isValid())
            i64(dt.toUTC().toSecsSinceEpoch());
    }
    void stringList(const QStringList &list)
    {
        u32(static_cast<uint32_t>(list.size()));
        for (const QString &s : list)
            str(s);
    }
    const QByteArray &bytesOut() const { return m_buf; }

private:
    QByteArray m_buf;
};

class Reader {
public:
    explicit Reader(const QByteArray &data) : m_data(data) {}

    uint8_t u8()
    {
        need(1);
        return static_cast<uint8_t>(m_data.at(m_off++));
    }
    uint32_t u32()
    {
        need(4);
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i)
            v = (v << 8) | static_cast<uint8_t>(m_data.at(m_off++));
        return v;
    }
    uint64_t u64()
    {
        need(8);
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i)
            v = (v << 8) | static_cast<uint8_t>(m_data.at(m_off++));
        return v;
    }
    int64_t i64() { return static_cast<int64_t>(u64()); }
    bool boolean() { return u8() != 0; }
    QByteArray raw(size_t n)
    {
        need(static_cast<qsizetype>(n));
        QByteArray out = m_data.sliced(m_off, static_cast<qsizetype>(n));
        m_off += static_cast<qsizetype>(n);
        return out;
    }
    QString str()
    {
        const uint32_t len = u32();
        if (len > (64u << 20))
            fail("Vault data is corrupted");
        return QString::fromUtf8(raw(len));
    }
    SecureBytes secBytes()
    {
        const uint32_t len = u32();
        if (len > (64u << 20))
            fail("Vault data is corrupted");
        const QByteArray b = raw(len);
        SecureBytes out(b.size());
        if (!b.isEmpty())
            std::memcpy(out.data(), b.constData(), static_cast<size_t>(b.size()));
        return out;
    }
    QUuid uuid() { return QUuid::fromRfc4122(raw(16)); }
    QDateTime dateTime()
    {
        if (!boolean())
            return {};
        return QDateTime::fromSecsSinceEpoch(i64(), QTimeZone::utc());
    }
    QStringList stringList()
    {
        const uint32_t count = u32();
        if (count > 100000)
            fail("Vault data is corrupted");
        QStringList out;
        out.reserve(static_cast<qsizetype>(count));
        for (uint32_t i = 0; i < count; ++i)
            out.append(str());
        return out;
    }
    bool atEnd() const { return m_off >= m_data.size(); }

private:
    void need(qsizetype n) const
    {
        if (n < 0 || m_off + n > m_data.size())
            fail("Vault data is corrupted");
    }
    const QByteArray &m_data;
    qsizetype m_off = 0;
};

// --- Header ------------------------------------------------------------------

void appendU32(QByteArray &out, uint32_t v)
{
    for (int i = 3; i >= 0; --i)
        out.append(char((v >> (i * 8)) & 0xFF));
}

QByteArray buildHeaderPrefix(const VaultHeader &h)
{
    QByteArray out;
    out.append(kMagic.data(), static_cast<qsizetype>(kMagic.size()));
    appendU32(out, kFormatVersion);
    appendU32(out, kKdfArgon2id);
    appendU32(out, h.kdf.memoryKiB);
    appendU32(out, h.kdf.iterations);
    appendU32(out, h.kdf.parallelism);
    out.append(reinterpret_cast<const char *>(h.salt.data()),
               static_cast<qsizetype>(h.salt.size()));
    out.append(reinterpret_cast<const char *>(h.wrapNonce.data()),
               static_cast<qsizetype>(h.wrapNonce.size()));
    out.append(reinterpret_cast<const char *>(h.wrappedKey.data()),
               static_cast<qsizetype>(h.wrappedKey.size()));
    return out;
}

VaultHeader parseHeader(const QByteArray &file, QByteArray &payloadNonceOut)
{
    if (file.size() < kHeaderLen + 8)
        fail("Vault file is corrupted or not an AetherGuard vault");
    if (std::memcmp(file.constData(), kMagic.data(), kMagic.size()) != 0)
        fail("This file is not an AetherGuard vault");
    Reader r(file);
    r.raw(8);
    if (r.u32() != kFormatVersion)
        fail("Unsupported vault format version");
    if (r.u32() != kKdfArgon2id)
        fail("Unsupported key-derivation algorithm in vault");
    VaultHeader h;
    h.kdf.memoryKiB = r.u32();
    h.kdf.iterations = r.u32();
    h.kdf.parallelism = r.u32();
    if (h.kdf.memoryKiB == 0 || h.kdf.memoryKiB > (1u << 21) || h.kdf.iterations == 0
        || h.kdf.iterations > 100 || h.kdf.parallelism == 0 || h.kdf.parallelism > 256)
        fail("Vault file is corrupted (invalid KDF parameters)");
    const QByteArray salt = r.raw(kSaltLen);
    const QByteArray wrapNonce = r.raw(kNonceLen);
    const QByteArray wrapped = r.raw(kWrappedLen);
    h.salt.assign(salt.begin(), salt.end());
    h.wrapNonce.assign(wrapNonce.begin(), wrapNonce.end());
    h.wrappedKey.assign(wrapped.begin(), wrapped.end());
    payloadNonceOut = r.raw(kNonceLen);
    return h;
}

// --- Atomic file write -------------------------------------------------------

void syncFile(QFile &file)
{
#if defined(Q_OS_UNIX)
    ::fsync(file.handle());
#else
    (void)file; // Windows: temp+rename keeps the window tiny; see README.
#endif
}

void writeAtomically(const QString &path, const QByteArray &contents)
{
    const std::string dest = path.toStdString();
    const std::string tmp = dest + ".tmp";
    {
        QFile f(QString::fromStdString(tmp));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            fail("Could not write vault file (check folder permissions)");
        if (f.write(contents) != contents.size()) {
            f.close();
            QFile::remove(QString::fromStdString(tmp));
            fail("Could not write vault file (disk full?)");
        }
        syncFile(f);
        f.close();
        if (f.error() != QFileDevice::NoError) {
            QFile::remove(QString::fromStdString(tmp));
            fail("Could not write vault file");
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, dest, ec);
    if (ec) {
        QFile::remove(path);
        std::filesystem::rename(tmp, dest, ec);
        if (ec) {
            QFile::remove(QString::fromStdString(tmp));
            fail("Could not replace vault file");
        }
    }
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        fail("Could not open vault file");
    const QByteArray data = f.readAll();
    if (data.isEmpty() && f.size() > 0)
        fail("Could not read vault file");
    return data;
}

SecureBytes wrapKey(const SecureBytes &kek, const SecureBytes &nonce,
                    std::span<const uint8_t> aad, std::span<const uint8_t> vaultKey)
{
    const QByteArray ct = aes256GcmEncrypt(kek, nonce, aad, vaultKey);
    SecureBytes out(ct.size());
    if (!ct.isEmpty())
        std::memcpy(out.data(), ct.constData(), static_cast<size_t>(ct.size()));
    return out;
}

} // namespace

QByteArray VaultHeader::authenticatedPrefix() const
{
    // The AAD deliberately excludes the wrapped-key field itself (it is the
    // output of the wrapping operation); every other header byte is bound.
    VaultHeader copy = *this;
    copy.wrappedKey = SecureBytes{};
    return buildHeaderPrefix(copy);
}

// --- Serialisation ----------------------------------------------------------

QByteArray serializeVault(const VaultData &data)
{
    Writer w;
    w.raw(std::span<const uint8_t>(
        reinterpret_cast<const uint8_t *>(kCanary.data()), kCanary.size()));
    w.u64(data.revision);
    w.dateTime(data.createdAt);

    w.u32(static_cast<uint32_t>(data.groups.size()));
    for (const Group &g : data.groups) {
        w.uuid(g.id);
        w.str(g.name);
    }

    w.u32(static_cast<uint32_t>(data.entries.size()));
    for (const Entry &e : data.entries) {
        w.uuid(e.id);
        w.str(e.title);
        w.str(e.username);
        w.bytes(e.password);
        w.str(e.url);
        w.str(e.notes);
        w.str(e.totpSecret);
        w.uuid(e.groupId);
        w.stringList(e.tags);
        w.boolean(e.favorite);
        w.dateTime(e.createdAt);
        w.dateTime(e.modifiedAt);
        w.dateTime(e.expiresAt);
        w.u32(static_cast<uint32_t>(e.attachments.size()));
        for (const Attachment &a : e.attachments) {
            w.str(a.name);
            w.u32(static_cast<uint32_t>(a.data.size()));
            w.raw(a.data);
        }
    }
    return w.bytesOut();
}

VaultData deserializeVault(const QByteArray &plain)
{
    Reader r(plain);
    const QByteArray canary = r.raw(kCanary.size());
    if (std::memcmp(canary.constData(), kCanary.data(), kCanary.size()) != 0)
        fail("Vault data is corrupted");

    VaultData data;
    data.revision = r.u64();
    data.createdAt = r.dateTime();

    const uint32_t groupCount = r.u32();
    if (groupCount > 100000)
        fail("Vault data is corrupted");
    data.groups.reserve(static_cast<qsizetype>(groupCount));
    for (uint32_t i = 0; i < groupCount; ++i) {
        Group g;
        g.id = r.uuid();
        g.name = r.str();
        data.groups.append(g);
    }

    const uint32_t entryCount = r.u32();
    if (entryCount > 1000000)
        fail("Vault data is corrupted");
    data.entries.reserve(static_cast<qsizetype>(entryCount));
    for (uint32_t i = 0; i < entryCount; ++i) {
        Entry e;
        e.id = r.uuid();
        e.title = r.str();
        e.username = r.str();
        e.password = r.secBytes();
        e.url = r.str();
        e.notes = r.str();
        e.totpSecret = r.str();
        e.groupId = r.uuid();
        e.tags = r.stringList();
        e.favorite = r.boolean();
        e.createdAt = r.dateTime();
        e.modifiedAt = r.dateTime();
        e.expiresAt = r.dateTime();
        const uint32_t attCount = r.u32();
        if (attCount > 10000)
            fail("Vault data is corrupted");
        for (uint32_t a = 0; a < attCount; ++a) {
            Attachment att;
            att.name = r.str();
            const uint32_t len = r.u32();
            if (len > (256u << 20))
                fail("Vault data is corrupted");
            att.data = r.raw(len);
            e.attachments.push_back(std::move(att));
        }
        data.entries.append(std::move(e));
    }
    if (!r.atEnd())
        fail("Vault data is corrupted (trailing bytes)");
    return data;
}

// --- File operations ----------------------------------------------------------

OpenedVault createVaultFile(const QString &pathIn,
                            std::span<const uint8_t> masterPassword,
                            const KdfParams &kdf, VaultData data)
{
    const QString path = normalizePath(pathIn);
    if (!QFileInfo(path).dir().exists())
        fail("The destination folder does not exist");
    if (QFileInfo::exists(path))
        fail("A file already exists at that location");
    if (masterPassword.size() < 8)
        fail("Master password must be at least 8 characters");

    VaultHeader header;
    header.kdf = kdf;
    header.salt = randomBytes(kSaltLen);
    header.wrapNonce = randomBytes(kNonceLen);

    SecureBytes kek = argon2id(masterPassword, header.salt, kdf, kKeyLen);
    SecureBytes vaultKey = randomBytes(kKeyLen);
    const QByteArray prefix = buildHeaderPrefix(
        VaultHeader{kdf, header.salt, header.wrapNonce, SecureBytes{}});
    // AAD must not depend on the wrapped key itself; use the prefix with an
    // empty wrapped field, then store the real wrapped key in the header.
    // (buildHeaderPrefix with empty wrapped yields a shorter prefix — that
    // exact byte string is recomputed identically on open.)
    header.wrappedKey = wrapKey(kek, header.wrapNonce,
                                {reinterpret_cast<const uint8_t *>(prefix.constData()),
                                 static_cast<size_t>(prefix.size())},
                                vaultKey);
    wipe(kek);
    (void)prefix;

    data.revision = 1;
    if (!data.createdAt.isValid())
        data.createdAt = QDateTime::currentDateTimeUtc();

    const QByteArray fingerprint = saveVaultFile(path, data, header, vaultKey);
    (void)fingerprint;

    OpenedVault opened;
    opened.data = std::move(data);
    opened.vaultKey = std::move(vaultKey);
    opened.header = std::move(header);
    return opened;
}

OpenedVault openVaultFile(const QString &pathIn,
                          std::span<const uint8_t> masterPassword)
{
    const QString path = normalizePath(pathIn);
    const QByteArray file = readAll(path);
    QByteArray payloadNonce;
    VaultHeader header = parseHeader(file, payloadNonce);

    // Recompute the AAD prefix exactly as createVaultFile did: header with
    // the wrapped-key field omitted (empty). Both sides build it via
    // buildHeaderPrefix with an empty wrappedKey, so they agree.
    VaultHeader emptyWrapped = header;
    wipe(emptyWrapped.wrappedKey);
    emptyWrapped.wrappedKey = SecureBytes{};
    const QByteArray aad = buildHeaderPrefix(emptyWrapped);

    SecureBytes kek = argon2id(masterPassword, header.salt, header.kdf, kKeyLen);
    SecureBytes vaultKey;
    try {
        vaultKey = aes256GcmDecrypt(kek, header.wrapNonce,
                                    {reinterpret_cast<const uint8_t *>(aad.constData()),
                                     static_cast<size_t>(aad.size())},
                                    header.wrappedKey);
    } catch (...) {
        wipe(kek);
        fail("Wrong master password, or the vault file is corrupted");
    }
    wipe(kek);
    if (vaultKey.size() != kKeyLen)
        fail("Vault file is corrupted");

    // Payload: u64 length || ciphertext||tag, nonce after the header.
    Reader tail(file);
    tail.raw(static_cast<size_t>(kHeaderLen));
    const uint64_t payloadLen = tail.u64();
    if (payloadLen > (512ull << 20) || static_cast<uint64_t>(file.size())
                                            < static_cast<uint64_t>(kHeaderLen) + 8 + payloadLen)
        fail("Vault file is corrupted");

    const QByteArray ct = tail.raw(static_cast<size_t>(payloadLen));
    SecureBytes plain;
    try {
        plain = aes256GcmDecrypt(vaultKey,
                                 {reinterpret_cast<const uint8_t *>(payloadNonce.constData()),
                                  static_cast<size_t>(payloadNonce.size())},
                                 {reinterpret_cast<const uint8_t *>(aad.constData()),
                                  static_cast<size_t>(aad.size())},
                                 {reinterpret_cast<const uint8_t *>(ct.constData()),
                                  static_cast<size_t>(ct.size())});
    } catch (...) {
        fail("Wrong master password, or the vault file is corrupted");
    }

    const QByteArray compressed(plain.size() ? reinterpret_cast<const char *>(plain.data()) : "",
                                static_cast<qsizetype>(plain.size()));
    wipe(plain);
    const QByteArray decompressed = qUncompress(compressed);
    if (decompressed.isEmpty() && !compressed.isEmpty())
        fail("Vault file is corrupted");

    OpenedVault opened;
    opened.data = deserializeVault(decompressed);
    opened.vaultKey = std::move(vaultKey);
    opened.header = std::move(header);
    return opened;
}

QByteArray saveVaultFile(const QString &pathIn, const VaultData &data,
                         const VaultHeader &header,
                         std::span<const uint8_t> vaultKey)
{
    const QString path = normalizePath(pathIn);
    VaultHeader emptyWrapped = header;
    emptyWrapped.wrappedKey = SecureBytes{};
    const QByteArray aad = buildHeaderPrefix(emptyWrapped);

    const QByteArray plain = serializeVault(data);
    const QByteArray compressed = qCompress(plain, 6);

    const SecureBytes payloadNonce = randomBytes(kNonceLen);
    const QByteArray ct = aes256GcmEncrypt(
        vaultKey, payloadNonce,
        {reinterpret_cast<const uint8_t *>(aad.constData()),
         static_cast<size_t>(aad.size())},
        {reinterpret_cast<const uint8_t *>(compressed.constData()),
         static_cast<size_t>(compressed.size())});

    QByteArray out = buildHeaderPrefix(header);
    out.append(reinterpret_cast<const char *>(payloadNonce.data()),
               static_cast<qsizetype>(payloadNonce.size()));
    appendU32(out, static_cast<uint32_t>(ct.size() >> 32));
    appendU32(out, static_cast<uint32_t>(ct.size()));
    out += ct;

    writeAtomically(path, out);
    return sha256({reinterpret_cast<const uint8_t *>(out.constData()),
                   static_cast<size_t>(out.size())});
}

OpenedVault changeVaultPassword(const QString &pathIn, const VaultData &data,
                                const VaultHeader & /*oldHeader*/,
                                std::span<const uint8_t> vaultKey,
                                std::span<const uint8_t> newMasterPassword,
                                const KdfParams &newKdf)
{
    const QString path = normalizePath(pathIn);
    if (newMasterPassword.size() < 8)
        fail("Master password must be at least 8 characters");

    VaultHeader header;
    header.kdf = newKdf;
    header.salt = randomBytes(kSaltLen);
    header.wrapNonce = randomBytes(kNonceLen);

    SecureBytes kek = argon2id(newMasterPassword, header.salt, newKdf, kKeyLen);
    const QByteArray prefix = buildHeaderPrefix(
        VaultHeader{newKdf, header.salt, header.wrapNonce, SecureBytes{}});
    header.wrappedKey = wrapKey(kek, header.wrapNonce,
                                {reinterpret_cast<const uint8_t *>(prefix.constData()),
                                 static_cast<size_t>(prefix.size())},
                                vaultKey);
    wipe(kek);

    VaultData copy = data;
    copy.revision = data.revision + 1;
    saveVaultFile(path, copy, header, vaultKey);

    OpenedVault opened;
    opened.data = std::move(copy);
    opened.vaultKey.assign(vaultKey.begin(), vaultKey.end());
    opened.header = std::move(header);
    return opened;
}

QByteArray vaultFileFingerprint(const QString &pathIn)
{
    const QString path = normalizePath(pathIn);
    const QFileInfo fi(path);
    if (!fi.exists())
        return {};
    QByteArray out;
    const QByteArray head = readAll(path).left(256);
    out += head;
    out += QByteArray::number(fi.size());
    out += QByteArray::number(fi.lastModified().toSecsSinceEpoch());
    return sha256({reinterpret_cast<const uint8_t *>(out.constData()),
                   static_cast<size_t>(out.size())});
}

} // namespace ag
