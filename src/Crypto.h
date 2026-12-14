#pragma once

// Crypto primitives (Botan 3, pure C++).
//
// Security design:
//  * Master password -> Argon2id (memory-hard) -> key-encryption key.
//  * A random 256-bit vault key encrypts the whole payload with
//    AES-256-GCM (AEAD: confidentiality + tamper detection).
//  * The vault key is wrapped (AES-256-GCM) under the derived key, so the
//    master password can be changed by re-wrapping only, no re-encryption
//    of the payload is required.
//  * All key material lives in Botan::secure_vector, which wipes itself
//    on destruction. Nothing secret is ever logged.

#include <botan/secmem.h>

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <span>
#include <string_view>

namespace ag {

using SecureBytes = Botan::secure_vector<uint8_t>;

struct KdfParams {
    uint32_t memoryKiB = 64 * 1024; // 64 MiB
    uint32_t iterations = 3;
    uint32_t parallelism = 2;

    bool operator==(const KdfParams &) const = default;
};

// Sensible, machine-adapted defaults (stored per-vault in the file header,
// so vaults stay openable on any machine).
KdfParams defaultKdfParams();

// OS CSPRNG (Botan System_RNG -> getrandom / BCryptGenRandom).
SecureBytes randomBytes(size_t count);

// Argon2id. Throws std::exception on failure.
SecureBytes argon2id(std::span<const uint8_t> password,
                     std::span<const uint8_t> salt,
                     const KdfParams &params,
                     size_t outLen = 32);

// AES-256-GCM encryption. Returns ciphertext || 16-byte tag.
// `associatedData` is authenticated but not encrypted (file header bytes).
QByteArray aes256GcmEncrypt(std::span<const uint8_t> key,
                            std::span<const uint8_t> nonce,
                            std::span<const uint8_t> associatedData,
                            std::span<const uint8_t> plaintext);

// AES-256-GCM decryption. Throws on authentication failure (wrong key or
// tampered data) — callers must not distinguish the two cases.
SecureBytes aes256GcmDecrypt(std::span<const uint8_t> key,
                             std::span<const uint8_t> nonce,
                             std::span<const uint8_t> associatedData,
                             std::span<const uint8_t> ciphertextAndTag);

// Explicit wipe (secure_vector also wipes on destruction).
void wipe(SecureBytes &bytes) noexcept;
void wipe(std::span<uint8_t> bytes) noexcept;

// Conversions. QString copies cannot be wiped reliably (shared buffers in
// QML/JS), so these are used only transiently at the UI boundary.
SecureBytes toSecureBytes(QStringView utf8);
QString toString(const SecureBytes &bytes);

// Constant-time equality (for verifier/canary checks).
bool constantTimeEquals(std::span<const uint8_t> a,
                        std::span<const uint8_t> b) noexcept;

// SHA-256 hex digest (used to recognise our own writes vs. Syncthing's).
QByteArray sha256(std::span<const uint8_t> data);

} // namespace ag
