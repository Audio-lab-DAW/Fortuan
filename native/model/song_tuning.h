// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The song's own tuning (30 Dec 2026, the Roast Room's "own tunings: load a scale file, or drag a key up or down").
// The song keeps it as S.tun; a song without it plays as ever and its file does not change:
//   {name, root, a4, c0, c: [cents, cents, ..., the octave]}
//     root  0..11, the key (0 = C) the scale starts on; that key stands where it always does (C4 = 60 for C)
//     a4    concert pitch in Hz, 440 when missing: moves everything together
//     c0    cents the first note itself was moved by hand
//     c     the steps above the first note, as a Scala file lists them; the last one is where the scale starts again
// The engine gets it as text on every instrument ("tun", engine/core/key_tuning.h).
#pragma once
#include <cmath>
#include <string>
#include "value.h"

namespace fm::tuning {

constexpr int kMostSteps = 128;
constexpr double kA4Low = 380, kA4High = 480;

inline double numberOr(const Value& v, double d) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }

// "" = nothing to say: no tuning, or one that is the usual one
inline std::string engineText(const Value& tun) {
    if (!tun.isObj()) return "";
    const Value c = tun.get("c"); const size_t n = c.size();
    const double a4 = std::fmin(kA4High, std::fmax(kA4Low, numberOr(tun.get("a4"), 440)));
    const long long first = n ? std::llround(std::fmin(1200.0, std::fmax(-1200.0, numberOr(tun.get("c0"), 0))) * 1000) : 0;
    const long long shift = std::llround(1200000 * std::log2(a4 / 440)) + first;
    const int root = (((int)std::lround(numberOr(tun.get("root"), 0))) % 12 + 12) % 12;
    std::string o = std::to_string(60 + root) + " " + std::to_string(shift); bool usual = shift == 0;
    if (n == 0 || n > (size_t)kMostSteps) { if (usual) return ""; for (int i = 1; i <= 12; i++) o += " " + std::to_string(i * 100000); return o; }
    for (size_t i = 0; i < n; i++) {
        long long v = std::llround(std::fmin(12000.0, std::fmax(-12000.0, numberOr(c.at(i), 0))) * 1000);
        if (i + 1 < n) v -= first;   // the others stay when the first note is moved
        usual = usual && v == (long long)(i + 1) * 100000;
        o += " " + std::to_string(v);
        if (i + 1 == n && v <= 0) return "";
    }
    return usual && n % 12 == 0 ? "" : o;
}

}  // namespace fm::tuning
