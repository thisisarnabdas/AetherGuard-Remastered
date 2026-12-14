#include "Crypto.h"

#include <botan/aead.h>
#include <botan/argon2.h>
#include <botan/hash.h>
#include <botan/mem_ops.h>
#include <botan/system_rng.h>

#include <algorithm>
#include <atomic>
#include <thread>

namespace ag {

KdfParams defaultKdfParams()
{
    KdfParams p;
    const unsigned hc = std::thread::hardware_concurrency();
    // 1..4 lanes; Argon2id memory (64 MiB) and iterations dominate cost,
    // lanes only help up to the memory-bandwidth limit.
    p.parallelism = hc == 0 ? 2 : std::clamp<uint32_t>(hc / 2, 1, 4);
    return p;
}

SecureBytes randomBytes(size_t count)
{
    return Botan::system_rng().random_vec(count);
}

SecureBytes argon2id(std::span<const uint8_t> password,
                     std::span<const uint8_t> salt,
                     const KdfParams &params,
                     size_t outLen)
{
    Botan::Argon2 argon2(2 /* Argon2id */, params.memoryKiB, params.iterations,
                         params.parallelism);
    SecureBytes out(outLen);
    argon2.derive_key(out.data(), out.size(),
                      reinterpret_cast<const char *>(password.data()),
                      password.size(), salt.data(), salt.size());
    return out;
}

QByteArray aes256GcmEncrypt(std::span<const uint8_t> key,
                            std::span<const uint8_t> nonce,
                            std::span<const uint8_t> associatedData,
                            std::span<const uint8_t> plaintext)
{
    auto cipher = Botan::AEAD_Mode::create_or_throw("AES-256/GCM",
                                                    Botan::Cipher_Dir::Encryption);
    cipher->set_key(key);
    if (!associatedData.empty())
        cipher->set_associated_data(associatedData);
    cipher->start(nonce);

    SecureBytes buf(plaintext.begin(), plaintext.end());
    cipher->finish(buf); // encrypts in place, appends tag
    return QByteArray(reinterpret_cast<const char *>(buf.data()),
                      static_cast<qsizetype>(buf.size()));
}

SecureBytes aes256GcmDecrypt(std::span<const uint8_t> key,
                             std::span<const uint8_t> nonce,
                             std::span<const uint8_t> associatedData,
                             std::span<const uint8_t> ciphertextAndTag)
{
    auto cipher = Botan::AEAD_Mode::create_or_throw("AES-256/GCM",
                                                    Botan::Cipher_Dir::Decryption);
    cipher->set_key(key);
    if (!associatedData.empty())
        cipher->set_associated_data(associatedData);
    cipher->start(nonce);

    SecureBytes buf(ciphertextAndTag.begin(), ciphertextAndTag.end());
    cipher->finish(buf); // throws on tag mismatch
    return buf;
}

void wipe(std::span<uint8_t> bytes) noexcept
{
    // Volatile stores + compiler barrier: the optimiser may not elide
    // these (the buffer is live until the fence). Botan's SecureAllocator
    // additionally wipes freed pages, so clear()+shrink below is belt
    // and braces on top of this.
    volatile uint8_t *p = bytes.data();
    for (size_t i = 0; i < bytes.size(); ++i)
        p[i] = 0;
    std::atomic_signal_fence(std::memory_order_seq_cst);
}

void wipe(SecureBytes &bytes) noexcept
{
    wipe(std::span<uint8_t>(bytes.data(), bytes.size()));
    bytes.clear();
    bytes.shrink_to_fit();
}

SecureBytes toSecureBytes(QStringView utf8)
{
    const QByteArray bytes = utf8.toUtf8();
    SecureBytes out(bytes.size());
    if (!bytes.isEmpty())
        std::copy(bytes.begin(), bytes.end(), out.begin());
    return out;
}

QString toString(const SecureBytes &bytes)
{
    return QString::fromUtf8(reinterpret_cast<const char *>(bytes.data()),
                             static_cast<qsizetype>(bytes.size()));
}

bool constantTimeEquals(std::span<const uint8_t> a,
                        std::span<const uint8_t> b) noexcept
{
    return a.size() == b.size() && Botan::constant_time_compare(a, b);
}

QByteArray sha256(std::span<const uint8_t> data)
{
    auto hash = Botan::HashFunction::create_or_throw("SHA-256");
    hash->update(data);
    const auto digest = hash->final();
    return QByteArray(reinterpret_cast<const char *>(digest.data()),
                      static_cast<qsizetype>(digest.size()));
}

} // namespace ag
