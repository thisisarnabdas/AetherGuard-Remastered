#include "Totp.h"

#include <botan/mac.h>

#include <QUrl>
#include <QUrlQuery>

#include <array>
#include <stdexcept>

namespace ag::totp {
namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

int base32Value(QChar c)
{
    const char ch = c.toLatin1();
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a';
    if (ch >= '2' && ch <= '7') return ch - '2' + 26;
    return -1;
}

std::string macName(const QString &algorithm)
{
    if (algorithm.compare("SHA256", Qt::CaseInsensitive) == 0) return "HMAC(SHA-256)";
    if (algorithm.compare("SHA512", Qt::CaseInsensitive) == 0) return "HMAC(SHA-512)";
    return "HMAC(SHA-1)";
}

QString codeForCounter(const SecureBytes &key, quint64 counter,
                       const QString &algorithm, int digits)
{
    std::array<uint8_t, 8> msg{};
    for (int i = 7; i >= 0; --i) {
        msg[static_cast<size_t>(i)] = static_cast<uint8_t>(counter & 0xFF);
        counter >>= 8;
    }
    auto mac = Botan::MessageAuthenticationCode::create_or_throw(macName(algorithm));
    mac->set_key(key);
    mac->update(msg);
    const auto digest = mac->final();

    const size_t offset = digest.back() & 0x0F;
    const uint32_t binary = (uint32_t(digest[offset] & 0x7F) << 24)
                          | (uint32_t(digest[offset + 1]) << 16)
                          | (uint32_t(digest[offset + 2]) << 8)
                          | uint32_t(digest[offset + 3]);
    uint32_t modulus = 1;
    for (int i = 0; i < digits; ++i) modulus *= 10;
    return QString::number(binary % modulus).rightJustified(digits, QLatin1Char('0'));
}

} // namespace

SecureBytes base32Decode(const QString &text)
{
    QString cleaned;
    cleaned.reserve(text.size());
    for (const QChar c : text) {
        if (c == QLatin1Char(' ') || c == QLatin1Char('-') || c == QLatin1Char('\n'))
            continue;
        if (c == QLatin1Char('='))
            break; // padding begins; ignore the rest
        cleaned.append(c);
    }
    SecureBytes out;
    out.reserve((cleaned.size() * 5) / 8 + 1);
    uint32_t buffer = 0;
    int bitsLeft = 0;
    for (const QChar c : cleaned) {
        const int v = base32Value(c);
        if (v < 0)
            throw std::invalid_argument("Invalid Base32 character in TOTP secret");
        buffer = (buffer << 5) | static_cast<uint32_t>(v);
        bitsLeft += 5;
        if (bitsLeft >= 8) {
            bitsLeft -= 8;
            out.push_back(static_cast<uint8_t>((buffer >> bitsLeft) & 0xFF));
        }
    }
    return out;
}

QString base32Encode(std::span<const uint8_t> data)
{
    QString out;
    out.reserve(((data.size() + 4) / 5) * 8);
    uint32_t buffer = 0;
    int bitsLeft = 0;
    for (const uint8_t b : data) {
        buffer = (buffer << 8) | b;
        bitsLeft += 8;
        while (bitsLeft >= 5) {
            bitsLeft -= 5;
            out.append(kAlphabet[(buffer >> bitsLeft) & 0x1F]);
        }
    }
    if (bitsLeft > 0)
        out.append(kAlphabet[(buffer << (5 - bitsLeft)) & 0x1F]);
    while (out.size() % 8 != 0)
        out.append(QLatin1Char('='));
    return out;
}

ParsedUrl parseOtpauthUrl(const QString &url)
{
    ParsedUrl result;
    const QUrl u(url.trimmed());
    if (u.scheme().compare("otpauth", Qt::CaseInsensitive) != 0)
        return result;

    // otpauth://TYPE/label?... — QUrl exposes TYPE as the host.
    const QString kind = u.host();
    result.isTotp = kind.compare("totp", Qt::CaseInsensitive) == 0;
    if (!result.isTotp && kind.compare("hotp", Qt::CaseInsensitive) != 0)
        return result;

    const QUrlQuery q(u);
    Params &p = result.params;
    p.secretBase32 = q.queryItemValue(QStringLiteral("secret"));
    if (p.secretBase32.isEmpty())
        return result;
    const auto item = [&q](const char *key, const char *fallback) {
        const QString v = q.queryItemValue(QLatin1String(key));
        return v.isEmpty() ? QString::fromLatin1(fallback) : v;
    };
    p.digits = item("digits", "6").toInt();
    if (p.digits < 4 || p.digits > 10) p.digits = 6;
    p.periodSeconds = item("period", "30").toInt();
    if (p.periodSeconds <= 0) p.periodSeconds = 30;
    p.counter = item("counter", "0").toULongLong();
    const QString algo = item("algorithm", "SHA1").toUpper();
    if (algo == "SHA256" || algo == "SHA512") p.algorithm = algo;
    result.issuer = q.queryItemValue(QStringLiteral("issuer"));
    result.label = QUrl::fromPercentEncoding(u.path().mid(1).toUtf8());
    if (result.label.isEmpty())
        result.label = q.queryItemValue(QStringLiteral("label"));
    result.valid = true;
    return result;
}

QString buildOtpauthUrl(const Params &params, const QString &label,
                        const QString &issuer)
{
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("secret"), params.secretBase32);
    if (!issuer.isEmpty()) q.addQueryItem(QStringLiteral("issuer"), issuer);
    q.addQueryItem(QStringLiteral("algorithm"), params.algorithm.toUpper());
    q.addQueryItem(QStringLiteral("digits"), QString::number(params.digits));
    if (params.periodSeconds != 30)
        q.addQueryItem(QStringLiteral("period"), QString::number(params.periodSeconds));

    QUrl url;
    url.setScheme(QStringLiteral("otpauth"));
    url.setHost(QStringLiteral("totp"));
    url.setPath(QLatin1Char('/') + label);
    url.setQuery(q);
    return url.toString(QUrl::FullyEncoded);
}

QString hotp(const Params &params)
{
    const SecureBytes key = base32Decode(params.secretBase32);
    return codeForCounter(key, params.counter, params.algorithm, params.digits);
}

QString codeAt(const Params &params, const QDateTime &whenUtc)
{
    const qint64 step = whenUtc.toSecsSinceEpoch() / params.periodSeconds;
    const SecureBytes key = base32Decode(params.secretBase32);
    return codeForCounter(key, static_cast<quint64>(step), params.algorithm,
                          params.digits);
}

int secondsRemaining(const Params &params, const QDateTime &whenUtc)
{
    const qint64 now = whenUtc.toSecsSinceEpoch();
    const int elapsed = static_cast<int>(now % params.periodSeconds);
    return params.periodSeconds - elapsed;
}

} // namespace ag::totp
