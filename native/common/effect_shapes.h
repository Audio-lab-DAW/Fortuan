// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The learned copy of an effect (docs/native-ui/changeable-copies.md): what the part that learns (instruments/effect_learn.h) and
// the device that plays it (engine/core/dev_fcopy.h) have to do alike. A copy hears its input kInputs ways, each goes through a
// measured response of its own, and the sum is the effect:
//   0 the sound itself, 1 the other side of it, 2.. the sound bent by a fixed curve, after one of a few fixed filters (kFilters).
// With the responses measured by least squares this holds an EQ or a cabinet (0 is enough), width and rooms (0 and 1), and drives
// and amps with any curve and any filter behind it. It does not hold what moves by itself or answers slowly (chorus, compressors).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace al {
namespace fcopy {

constexpr int kCurves = 7, kGroups = 3, kMostInputs = 2 + kCurves * kGroups, kFilters = 14, kTurns = 8, kTaps = 4096, kPre = 64;   // kPre: how far a response reaches back before the sound (frames at 48 kHz)

// the filter in front of the curves: what a drive takes away or lifts before it bends the sound, or the band it bends by itself
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double step(double x) { const double y = b0 * x + z1 + 1e-20; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};
struct Front {
    int n = 0; std::array<Biquad, 6> q;
    float step(float x) { double v = x; for (int i = 0; i < n; i++) v = q[(size_t)i].step(v); return (float)v; }
};
// which: a filter, and 100 times a turn of phase
inline Front filterOf(int which, double sr) {
    Front f;
    auto add = [&](char k, double hz, double g = 0) {
        Biquad q; const double w = 2 * 3.14159265358979323846 * hz / sr, c = std::cos(w), s = std::sin(w);
        if (k == 'p') {   // a wide hill
            const double A = std::pow(10, g / 40), al = s / (2 * .6), a0 = 1 + al / A;
            q.b0 = (1 + al * A) / a0; q.b1 = -2 * c / a0; q.b2 = (1 - al * A) / a0; q.a1 = -2 * c / a0; q.a2 = (1 - al / A) / a0;
        } else if (k == 'L' || k == 'H') {   // the halves of a crossover: two of them
            const double al = s / 1.41421356237, a0 = 1 + al, m = k == 'L' ? 1 - c : 1 + c;
            q.b0 = q.b2 = m / 2 / a0; q.b1 = (k == 'L' ? m : -m) / a0; q.a1 = -2 * c / a0; q.a2 = (1 - al) / a0;
            f.q[(size_t)f.n++] = q;
        } else {   // one pole, as the parts of a pedal make it
            const double t = std::tan(w / 2), a0 = 1 + t;
            if (k == 'h') { q.b0 = 1 / a0; q.b1 = -1 / a0; } else { q.b0 = t / a0; q.b1 = t / a0; }
            q.a1 = (t - 1) / a0;
        }
        f.q[(size_t)f.n++] = q;
    };
    // the turn of phase at the top that a plug-in's own way up to a higher rate makes before its curve
    static const double T[kTurns][2] = {{0, 0}, {.15, 0}, {.35, 0}, {.6, 0}, {.8, 0}, {.35, .35}, {.6, .6}, {.8, .4}};
    for (double a : T[which / 100 % kTurns]) if (a > 0) { Biquad q; q.b0 = a; q.b1 = 1; q.a1 = a; f.q[(size_t)f.n++] = q; }
    switch (which % 100) {
        case 1: add('h', 120); break;
        case 2: add('h', 700); break;
        case 3: add('l', 4000); break;
        case 4: add('l', 1000); break;
        case 5: add('p', 800, 12); break;
        case 6: add('p', 3000, 12); break;
        case 7: add('L', 150); break;
        case 8: add('L', 400); break;
        case 9: add('H', 150); add('L', 2500); break;
        case 10: add('H', 400); add('L', 5000); break;
        case 11: add('H', 2500); break;
        case 12: add('H', 5000); break;
        case 13: add('H', 700); break;
        default: break;
    }
    return f;
}

constexpr float kSteep[5] = {1.5f, 5.f, 15.f, 45.f, 140.f};
inline void curves(float x, float* o) {
    for (int i = 0; i < 5; i++) o[i] = std::tanh(kSteep[i] * x);
    o[5] = o[1] * o[1]; o[6] = o[3] * o[3];   // the last two: sides that are not alike
}

// one side of the sound through the filter and the curves, at twice the rate, so that what a curve adds does not fold back
class Bender {
public:
    static constexpr int kHalf = 16, kLate = kHalf - 1;   // kLate: frames the curves come after the sound
    void init(int filter, double sr) { f_ = filterOf(filter, sr); z_.fill(0); for (auto& u : up_) u.fill(0); at_ = 0; uat_ = 0; }
    // o: kCurves numbers
    void step(float x, float* o) {
        const auto& h = taps();
        x = f_.step(x);
        at_ = (at_ + 1) & (kZ - 1); z_[(size_t)at_] = x;
        // the frame kHalf / 2 ago, and the point half a frame after it
        float mid = 0;
        for (int i = 0; i < kHalf; i++) mid += h[(size_t)i] * z_[(size_t)((at_ - i) & (kZ - 1))];
        const float now = z_[(size_t)((at_ - kHalf / 2) & (kZ - 1))];
        float a[kCurves], b[kCurves];
        curves(now, a); curves(mid, b);
        uat_ = (uat_ + 1) & (kZ - 1);
        for (int k = 0; k < kCurves; k++) {   // back to the rate: the frame itself and the half ones around it
            auto& u = up_[(size_t)k];
            u[(size_t)(uat_ * 2)] = a[k]; u[(size_t)(uat_ * 2 + 1)] = b[k];
            float s = 0;
            for (int i = 0; i < kHalf; i++) s += h[(size_t)i] * u[(size_t)(((uat_ - i) & (kZ - 1)) * 2 + 1)];
            o[k] = .5f * (u[(size_t)(((uat_ - kHalf / 2 + 1) & (kZ - 1)) * 2)] + s);
        }
    }

private:
    static constexpr int kZ = 32;
    static const std::array<float, kHalf>& taps() {   // half a frame between frames: a windowed sinc
        static const std::array<float, kHalf> h = [] {
            std::array<float, kHalf> t; double sum = 0;
            for (int i = 0; i < kHalf; i++) {
                const double p = i - kHalf / 2 + .5, w = .5 + .5 * std::cos(3.14159265358979323846 * p / (kHalf / 2.));
                sum += t[(size_t)i] = (float)(std::sin(3.14159265358979323846 * p) / (3.14159265358979323846 * p) * w);
            }
            for (float& v : t) v = (float)(v / sum);
            return t;
        }();
        return h;
    }
    Front f_;
    std::array<float, kZ> z_{};
    std::array<std::array<float, kZ * 2>, kCurves> up_{};
    int at_ = 0, uat_ = 0;
};

}  // namespace fcopy
}  // namespace al
