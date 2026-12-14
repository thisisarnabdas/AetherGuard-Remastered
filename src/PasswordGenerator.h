#pragma once

#include "Crypto.h"

#include <QString>

namespace ag {

struct GeneratorOptions {
    int length = 20;
    bool upper = true;
    bool lower = true;
    bool digits = true;
    bool symbols = true;
    bool excludeAmbiguous = false; // drops 0O1lI|`'\" etc.
};

// Cryptographically secure generation: OS CSPRNG with rejection sampling
// (no modulo bias). Guarantees at least one character from every selected
// class. Returns UTF-8 bytes in wipeable memory.
SecureBytes generatePassword(const GeneratorOptions &options);

struct StrengthInfo {
    int score = 0;          // 0 (very weak) .. 4 (excellent)
    double entropyBits = 0; // estimated
    QString label;          // human readable, localised by caller if desired
};

// Conservative entropy estimator used for UI guidance only (never for
// security decisions): character-pool size, length bonuses/penalties for
// repeats, sequences and a small built-in list of very common passwords.
StrengthInfo evaluateStrength(QStringView password);

} // namespace ag
