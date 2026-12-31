// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The sounds of Catch (dev_catch.h) as their overtones: its engine plays them, its picture (app/devices/fx_pics_catch.cpp) draws them.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace al {
namespace catchn {

constexpr int kOwnOver = 24;   // as many overtones the ear tells of a note (ear::kOver)
enum Sound { Own, Warm, Pure, Organ, Glass, Strings, Choir, Brass, Reed, Pulse, kSounds };
inline int soundOf(const std::string& s) {
    static const char* const N[kSounds] = {"own", "warm", "pure", "organ", "glass", "strings", "choir", "brass", "reed", "pulse"};
    for (int i = 0; i < kSounds; i++) if (s == N[i]) return i;
    return Warm;
}
// overtone h (1 = the note) of a sound at f Hz; loud: 0 to 1, how hard the note is played now; age: seconds since it began
inline double overtone(int s, int h, double f, double loud, double age, const float* over) {
    auto bump = [&](double at, double wide) { const double q = std::log2(f / at) / wide; return std::exp(-q * q); };
    switch (s) {
        case Own: return h <= kOwnOver ? over[h - 1] : 0;
        case Warm: { const double c = 500 + 3200 * loud * (.45 + .55 * std::exp(-age / .5)), q = f / c; return 1.0 / h / (1 + q * q * q); }
        case Pure: return h == 1 ? 1 : h == 2 ? .06 : 0;
        case Organ: return h == 1 ? 1 : h == 2 ? .8 : h == 3 ? .55 : h == 4 ? .4 : h == 6 ? .22 : h == 8 ? .3 : 0;
        case Glass: return h == 1 ? 1 : h == 4 ? .55 * std::exp(-age / .7) : h == 10 ? .3 * std::exp(-age / .22) : h == 17 ? .12 * std::exp(-age / .08) : 0;
        case Strings: return std::pow(h, -1.1) * (.45 + .9 * bump(480, .7) + .7 * bump(1150, .5) + .5 * bump(2900, .6)) / (1 + std::pow(f / 6500, 4));
        case Choir: return std::pow(h, -.7) * (.05 + 1.1 * bump(620, .42) + .7 * bump(1080, .28) + .22 * bump(2700, .3) + .14 * bump(3500, .3));
        case Brass: { const double c = 2.2 + 13 * loud * std::min(1.0, .35 + age / .06); return std::exp(-(h - 1) / c) * (.8 + .5 * bump(1300, .7)); }
        case Reed: return (h & 1 ? 1.0 : .12 + .3 * std::min(1.0, f / 2500)) * std::pow(h, -.85) / (1 + std::pow(f / 4200, 3));
        case Pulse: return std::fabs(std::sin(M_PI * h * .22)) / h / (1 + std::pow(f / (1800 + 5000 * loud), 2));
        default: return 0;
    }
}
inline bool lives(int s) { return s == Own || s == Warm || s == Glass || s == Brass || s == Pulse; }   // changes with loudness or age
inline double earWeight(double f) { return f / (f + 260) * (1 + 1.2 * std::exp(-std::pow(std::log2(f / 3200) / 1.3, 2))); }

}  // namespace catchn
}  // namespace al
