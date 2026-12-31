// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Headphone correction without a head microphone (docs/native-ui/headphones.md): a published curve of the model, and on top of it
// what your own ears find by making bands of noise sound as loud as one at 1 kHz.
//
// The sums. A band f at gain g sounds as loud as 1 kHz: g = -(H(f) - H(1k)) - (E(f) - E(1k)), H what the headphones do, E what your
// hearing does. On speakers g_s = -(S(f) - S(1k)) - (E(f) - E(1k)). What makes headphones sound as the speakers do is
// g - g_s: your hearing is gone from it. Without speakers, E is taken as average hearing (ISO 226), half trusted.
#pragma once
#include "al_biquad.h"
#include "al_roomsolve.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace al {
namespace head {

constexpr int kBands = 10;
constexpr double kHz[kBands] = {63, 125, 250, 500, 1000, 2000, 4000, 6300, 8000, 10000};
constexpr int kRef = 4;                       // 1 kHz, what every other band is held against
constexpr double kRate = 48000;               // curves are worked out at this rate; the engine's own filters run at the device's

inline double bandDb(const room::Bell& b, double hz) {
    const double f = std::min(b.hz, kRate * 0.45);
    const dsp::Biquad q = b.type == 1 ? dsp::Biquad::lowShelf(f, b.q, b.db, kRate) : b.type == 2 ? dsp::Biquad::highShelf(f, b.q, b.db, kRate) : dsp::Biquad::trueBell(f, b.q, b.db, kRate);
    const std::complex<double> z = std::polar(1.0, -2 * 3.14159265358979323846 * hz / kRate), z2 = z * z;
    return 20 * std::log10(std::max(1e-9, std::abs((q.b0 + q.b1 * z + q.b2 * z2) / (1.0 + q.a1 * z + q.a2 * z2))));
}
inline double curveDb(const std::vector<room::Bell>& v, double hz) { double d = 0; for (const auto& b : v) d += bandDb(b, hz); return d; }
// how far the loudest point of a curve goes over 0 dB: that much is taken off before it, so that nothing clips
inline double peakDb(const std::vector<room::Bell>& v) { double m = 0; for (int i = 0; i <= 240; ++i) m = std::max(m, curveDb(v, 20 * std::pow(1000.0, i / 240.0))); return m; }

// "p 105 6 0.7;l ...;h ..." as native/app/res/headphones/opra.tsv writes bands
inline std::vector<room::Bell> readBands(const std::string& s) {
    std::vector<room::Bell> v; std::istringstream all(s); std::string one;
    while (std::getline(all, one, ';')) {
        std::istringstream in(one); in.imbue(std::locale::classic()); char t = 0; room::Bell b{0, 0, 0.7};
        if (!(in >> t >> b.hz >> b.db >> b.q) || !(b.hz > 0) || !(b.q > 0)) continue;
        b.type = t == 'l' ? 1 : t == 'h' ? 2 : 0; b.db = std::clamp(b.db, -24.0, 24.0); v.push_back(b);
    }
    return v;
}

// what average hearing needs at hz to sound as loud as 60 phon at 1 kHz, dB SPL (ISO 226:2003)
inline double equalLoudness(int band) {
    static const double af[kBands] = {.409, .349, .301, .267, .250, .243, .242, .245, .254, .271};
    static const double lu[kBands] = {-13.0, -6.2, -2.0, 0.0, 0.0, -1.0, 1.2, -7.1, -11.2, -10.7};
    static const double tf[kBands] = {37.5, 22.1, 11.4, 4.4, 2.4, -1.3, -5.4, 6.0, 12.6, 13.9};
    const double a = 4.47e-3 * (std::pow(10.0, 0.025 * 60) - 1.15) + std::pow(0.4 * std::pow(10.0, (tf[band] + lu[band]) / 10 - 9), af[band]);
    return 10 / af[band] * std::log10(a) - lu[band] + 94;
}

// what was matched: the gains of every round added up
struct Matches {
    std::array<double, kBands> sum{}; int rounds = 0;
    void add(const std::array<double, kBands>& g) { for (int i = 0; i < kBands; ++i) sum[(size_t)i] += g[(size_t)i]; ++rounds; }
    double at(int i) const { return rounds ? sum[(size_t)i] / rounds : 0; }
};

// the dB to add at each band, 0 at 1 kHz
inline std::array<double, kBands> wanted(const Matches& phones, const Matches& speakers) {
    std::array<double, kBands> w{}; if (!phones.rounds) return w;
    for (int i = 0; i < kBands; ++i) {
        const double g = phones.at(i) - phones.at(kRef);
        const double d = speakers.rounds ? g - (speakers.at(i) - speakers.at(kRef)) : 0.5 * (g - (equalLoudness(i) - equalLoudness(kRef)));
        const double most = speakers.rounds ? 9 : 6;
        w[(size_t)i] = i == kRef ? 0 : std::clamp(d, -most, most);
    }
    return w;
}

// bells that together do that at the band centres
inline std::vector<room::Bell> bellsFor(const std::array<double, kBands>& w) {
    static const double q[kBands] = {1.2, 1.2, 1.2, 1.2, 1.2, 1.3, 1.6, 2.4, 3.0, 2.4};
    std::vector<room::Bell> v; for (int i = 0; i < kBands; ++i) v.push_back({kHz[i], w[(size_t)i], q[i]});
    for (int pass = 0; pass < 24; ++pass)
        for (int i = 0; i < kBands; ++i) v[(size_t)i].db = std::clamp(v[(size_t)i].db + 0.6 * (w[(size_t)i] - curveDb(v, kHz[i])), -12.0, 12.0);
    v.erase(std::remove_if(v.begin(), v.end(), [](const room::Bell& b) { return std::fabs(b.db) < 0.05; }), v.end());
    return v;
}

}  // namespace head
}  // namespace al
