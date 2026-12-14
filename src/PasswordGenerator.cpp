#include "PasswordGenerator.h"

#include <QRegularExpression>

#include <botan/system_rng.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ag {
namespace {

QString poolFor(bool upper, bool lower, bool digits, bool symbols,
                bool excludeAmbiguous, QStringList &classPools)
{
    const auto filter = [excludeAmbiguous](const char *chars) {
        QString out = QString::fromLatin1(chars);
        if (excludeAmbiguous)
            out.remove(QRegularExpression(R"([0O1lI|`'"\\])"));
        return out;
    };
    if (upper)   classPools.append(filter("ABCDEFGHIJKLMNOPQRSTUVWXYZ"));
    if (lower)   classPools.append(filter("abcdefghijklmnopqrstuvwxyz"));
    if (digits)  classPools.append(filter("0123456789"));
    if (symbols) classPools.append(filter("!@#$%^&*()_+-=[]{}|;:,.<>?"));
    QString all;
    for (const auto &p : classPools)
        all += p;
    return all;
}

// Unbiased index in [0, n) via rejection sampling from the OS CSPRNG.
size_t uniformBelow(size_t n)
{
    auto &rng = Botan::system_rng();
    // Largest multiple of n that fits in a byte/word draw.
    const size_t limit = 256 - (256 % n);
    uint8_t byte = 0;
    do {
        rng.randomize(&byte, 1);
    } while (byte >= limit);
    return byte % n;
}

} // namespace

SecureBytes generatePassword(const GeneratorOptions &options)
{
    if (options.length < 1 || options.length > 512)
        throw std::invalid_argument("Password length out of range");

    QStringList classes;
    const QString pool = poolFor(options.upper, options.lower, options.digits,
                                 options.symbols, options.excludeAmbiguous, classes);
    if (pool.isEmpty() || classes.isEmpty())
        throw std::invalid_argument("Select at least one character type");
    if (options.length < static_cast<int>(classes.size()))
        throw std::invalid_argument("Length is shorter than the number of character types");

    // One guaranteed character per selected class, then fill, then shuffle
    // (Fisher-Yates with uniformBelow) so the guaranteed positions leak
    // nothing about the class structure.
    QString result;
    result.reserve(options.length);
    for (const auto &cls : classes)
        result.append(cls.at(static_cast<qsizetype>(uniformBelow(static_cast<size_t>(cls.size())))));
    while (result.size() < options.length)
        result.append(pool.at(static_cast<qsizetype>(uniformBelow(static_cast<size_t>(pool.size())))));

    for (qsizetype i = result.size() - 1; i > 0; --i) {
        const qsizetype j = static_cast<qsizetype>(uniformBelow(static_cast<size_t>(i + 1)));
        const QChar tmp = result.at(i);
        result.replace(i, 1, result.at(j));
        result.replace(j, 1, tmp);
    }

    SecureBytes out(static_cast<size_t>(result.size()));
    for (qsizetype i = 0; i < result.size(); ++i)
        out[static_cast<size_t>(i)] = static_cast<uint8_t>(result.at(i).toLatin1());
    return out;
}

StrengthInfo evaluateStrength(QStringView password)
{
    StrengthInfo info;
    if (password.isEmpty()) {
        info.label = QStringLiteral("Empty");
        return info;
    }

    static const std::set<QString> veryCommon = {
        QStringLiteral("password"), QStringLiteral("123456"), QStringLiteral("123456789"),
        QStringLiteral("qwerty"), QStringLiteral("letmein"), QStringLiteral("admin"),
        QStringLiteral("welcome"), QStringLiteral("iloveyou"), QStringLiteral("monkey"),
        QStringLiteral("dragon"), QStringLiteral("football"), QStringLiteral("sunshine"),
        QStringLiteral("master"), QStringLiteral("shadow"), QStringLiteral("superman"),
        QStringLiteral("trustno1"), QStringLiteral("password1"), QStringLiteral("123123"),
        QStringLiteral("111111"), QStringLiteral("abc123")};

    const QString pw = password.toString();
    const QString lower = pw.toLower();
    if (veryCommon.count(lower)) {
        info.score = 0;
        info.entropyBits = 4;
        info.label = QStringLiteral("Very weak — this password is in public breach lists");
        return info;
    }

    double pool = 0;
    bool hasLower = false, hasUpper = false, hasDigit = false, hasSymbol = false;
    for (const QChar c : pw) {
        if (c.isLower()) hasLower = true;
        else if (c.isUpper()) hasUpper = true;
        else if (c.isDigit()) hasDigit = true;
        else hasSymbol = true;
    }
    if (hasLower) pool += 26;
    if (hasUpper) pool += 26;
    if (hasDigit) pool += 10;
    if (hasSymbol) pool += 33;
    if (pool == 0) pool = 26;

    double entropy = static_cast<double>(pw.size()) * std::log2(pool);

    // Penalties: repeated characters and ascending/descending runs.
    double penalty = 0;
    int run = 1;
    for (qsizetype i = 1; i < pw.size(); ++i) {
        if (pw[i] == pw[i - 1]) {
            ++run;
            if (run >= 3) penalty += 2.0 * (run - 2);
        } else {
            run = 1;
        }
    }
    int seq = 1;
    for (qsizetype i = 1; i < pw.size(); ++i) {
        const int d = pw[i].unicode() - pw[i - 1].unicode();
        if (d == 1 || d == -1) {
            ++seq;
            if (seq >= 4) penalty += 3.0 * (seq - 3);
        } else {
            seq = 1;
        }
    }
    entropy = std::max(0.0, entropy - penalty);
    info.entropyBits = entropy;

    if (entropy < 28)      { info.score = 0; info.label = QStringLiteral("Very weak"); }
    else if (entropy < 45) { info.score = 1; info.label = QStringLiteral("Weak"); }
    else if (entropy < 65) { info.score = 2; info.label = QStringLiteral("Fair"); }
    else if (entropy < 100){ info.score = 3; info.label = QStringLiteral("Strong"); }
    else                   { info.score = 4; info.label = QStringLiteral("Excellent"); }
    return info;
}

} // namespace ag
