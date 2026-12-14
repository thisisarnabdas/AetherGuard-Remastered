#pragma once

#include "Crypto.h"

#include <QDateTime>
#include <QString>

namespace ag {

// RFC 4226 HOTP / RFC 6238 TOTP (SHA-1 by default; SHA-256/512 supported
// via otpauth:// URLs), plus Base32 secret decoding and otpauth URL parsing.
namespace totp {

// Accepts Base32 with padding, whitespace and hyphens. Throws on bad input.
SecureBytes base32Decode(const QString &text);
QString base32Encode(std::span<const uint8_t> data);

struct Params {
    QString secretBase32;
    QString algorithm = QStringLiteral("SHA1"); // SHA1 | SHA256 | SHA512
    int digits = 6;
    int periodSeconds = 30;
    quint64 counter = 0; // HOTP only
};

struct ParsedUrl {
    bool valid = false;
    bool isTotp = true; // false => HOTP
    Params params;
    QString label;  // issuer:account (best effort)
    QString issuer;
};

// Parses otpauth://totp/Issuer:account?secret=...&digits=6&period=30&algorithm=SHA256
ParsedUrl parseOtpauthUrl(const QString &url);
QString buildOtpauthUrl(const Params &params, const QString &label,
                        const QString &issuer);

QString hotp(const Params &params); // uses params.counter
QString codeAt(const Params &params, const QDateTime &whenUtc);
// Seconds until the current TOTP window rolls over (0..period-1).
int secondsRemaining(const Params &params, const QDateTime &whenUtc);

} // namespace totp
} // namespace ag
