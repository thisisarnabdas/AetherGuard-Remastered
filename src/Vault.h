#pragma once

// AetherGuard vault database.
//
// A deliberately small, fast, portable binary format (inspired by the
// KeePassXC/KDBX model, but implemented from scratch — a single file,
// no XML, no streaming parser):
//
//   header (plaintext, authenticated as AEAD associated data):
//     magic "AGVAULT1" | u32 version | u32 kdfAlgo(1=Argon2id)
//     u32 kdfMemoryKiB | u32 kdfIterations | u32 kdfParallelism
//     32B salt | 12B wrapNonce | 48B wrappedVaultKey (ct||tag)
//     12B payloadNonce
//   payload (AES-256-GCM under the random vault key):
//     u64 ciphertext length, then ciphertext||tag
//     plaintext = zlib( canary(16B) || u64 revision || groups || entries )
//
// The vault key itself is random and wrapped under an Argon2id-derived
// key-encryption key, so changing the master password only re-wraps
// 32 bytes. All multi-byte integers are big-endian; strings are UTF-8
// with a u32 length prefix. Entry passwords are stored as wipeable
// Botan secure_vectors while the vault is unlocked.

#include "Crypto.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <vector>

namespace ag {

struct Attachment {
    QString name;
    QByteArray data;
};

struct Entry {
    QUuid id;
    QString title;
    QString username;
    SecureBytes password;          // wipeable
    QString url;
    QString notes;
    QString totpSecret;            // Base32 secret or full otpauth:// URL
    QUuid groupId;                 // null UUID = uncategorised
    QStringList tags;
    bool favorite = false;
    QDateTime createdAt;
    QDateTime modifiedAt;
    QDateTime expiresAt;           // invalid = never expires
    std::vector<Attachment> attachments;
};

struct Group {
    QUuid id;
    QString name;
};

struct VaultData {
    QList<Group> groups;
    QList<Entry> entries;
    quint64 revision = 0; // incremented on every save (multi-device sync)
    QDateTime createdAt;
};

struct VaultHeader {
    KdfParams kdf;
    SecureBytes salt;           // 32 bytes
    SecureBytes wrapNonce;      // 12 bytes
    SecureBytes wrappedKey;     // 48 bytes (ct||tag of the vault key)
    // Associated-data prefix: everything in the file before the payload
    // nonce. Recomputed when (re)writing; verified implicitly by AEAD.
    QByteArray authenticatedPrefix() const;
};

struct OpenedVault {
    VaultData data;
    SecureBytes vaultKey;   // 32 bytes, wipeable
    VaultHeader header;
};

// --- Serialisation (plaintext side; caller encrypts) ----------------------
QByteArray serializeVault(const VaultData &data);
VaultData deserializeVault(const QByteArray &plain); // throws std::runtime_error

// --- File operations --------------------------------------------------------

// Creates a new vault file (fails if it exists). Derives the KEK from
// `masterPassword`, generates a random vault key, writes revision 1.
OpenedVault createVaultFile(const QString &path,
                            std::span<const uint8_t> masterPassword,
                            const KdfParams &kdf, VaultData data);

// Opens and decrypts a vault. Throws std::runtime_error with a generic
// message on wrong password / corruption (no oracle).
OpenedVault openVaultFile(const QString &path,
                          std::span<const uint8_t> masterPassword);

// Saves `data` (revision is incremented by the caller) atomically:
// write temp file in the same directory, sync, then rename over the
// destination. Returns the SHA-256 of the written file so the caller can
// tell its own writes apart from Syncthing-delivered changes.
QByteArray saveVaultFile(const QString &path, const VaultData &data,
                         const VaultHeader &header,
                         std::span<const uint8_t> vaultKey);

// Re-wraps the vault key under a new master password and rewrites the file
// (new salt + KDF params). `data` must be the currently decrypted content.
OpenedVault changeVaultPassword(const QString &path, const VaultData &data,
                                const VaultHeader &oldHeader,
                                std::span<const uint8_t> vaultKey,
                                std::span<const uint8_t> newMasterPassword,
                                const KdfParams &newKdf);

// Cheap identity of the vault file on disk (size + mtime + quick hash of
// the header is enough to notice external changes before a full decrypt).
QByteArray vaultFileFingerprint(const QString &path);

} // namespace ag
