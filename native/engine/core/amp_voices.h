// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Drive's amplifiers and their cabinets (30 Dec 2026): what makes each of them itself, as numbers. A file of its own because the app
// draws the tone with the same numbers and the same filters (native/app/devices/fx_pics2.cpp). Made by ear and by measuring for
// Fortuan; no recording of a cabinet and no circuit of a maker is in it.
#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace al {
namespace amp {

struct Voice {
    const char* id;
    double tight;                 // Hz: lows below it stay out of the first valve, or they turn to mud
    double soft;                  // dB the lows under 250 Hz go into the valves lower ...
    double back;                  // ... and how much of it comes back after them
    int valves;                   // stages one after the other
    double from, to;              // dB of gain at Drive 0 and 100
    double lean;                  // how far off centre the first valve works: the even overtones
    double top;                   // Hz: how bright the way between the valves is
    double lf, mf, hf;            // where Low, Middle and High turn
    double l0, m0, h0;            // dB: what they stand at in this amp when their dials are at the middle
    double power, sag;            // how hard the last valve is pushed, and how much a loud note pulls it down
    int cab;                      // its own cabinet
    double level[5];              // dB that make it as loud as what goes in, at Drive 0, 25, 50, 75 and 100 (measured: alampcheck --level)
};
struct Cabinet { const char* id; int cones; double hp, rf, rdb, df, ddb, pf, pdb, lp; };   // low end, its resonance, a dip, the bite, the top

constexpr int kAmps = 5, kCabs = 4;
inline const Voice& voice(int i) {
    static const Voice v[kAmps] = {
        {"clean", 50, 0, 0, 1, -2, 20, .15, 9000, 120, 500, 2600, 2, -4, 3, .5, .15, 1, {4.0, -1.3, -6.2, -10.4, -13.6}},
        {"blues", 75, 3, 1, 2, 4, 34, .35, 7000, 130, 600, 2300, 1, -1, 1, .9, .5, 0, {-4.0, -10.0, -14.8, -18.0, -19.9}},
        {"rock", 110, 6, 3, 2, 14, 46, .3, 6500, 120, 750, 2400, 2, 3, 1, 1.1, .3, 2, {-14.8, -18.6, -20.9, -21.9, -22.4}},
        {"lead", 140, 9, 6, 3, 20, 62, .25, 6000, 110, 700, 2600, 2, 0, 2, .9, .15, 2, {-16.3, -20.3, -21.8, -22.3, -22.4}},
        {"bass", 28, 10, 9, 2, 0, 36, .3, 5000, 90, 650, 2000, 5, 1, -1, .8, .35, 3, {3.1, -4.6, -10.2, -13.0, -13.9}},
    };
    return v[std::min(kAmps - 1, std::max(0, i))];
}
inline const Cabinet& cabinet(int i) {
    static const Cabinet c[kCabs] = {
        {"one", 1, 90, 135, 2.5, 460, -2, 3000, 5, 5200},
        {"two", 2, 78, 120, 2, 620, -2, 2700, 4, 5600},
        {"four", 4, 75, 108, 4, 420, -3, 2800, 5, 4900},
        {"eight", 8, 38, 72, 3, 520, -2, 2200, 1.5, 4300},
    };
    return c[std::min(kCabs - 1, std::max(0, i))];
}
inline int ampOf(const std::string& s) { for (int i = 0; i < kAmps; i++) if (s == voice(i).id) return i; return -1; }   // -1: no amp, the plain curve
// the cabinet: "own" is the amp's, "off" none (-1)
inline int cabOf(const std::string& s, int amp) { if (s == "off") return -1; for (int i = 0; i < kCabs; i++) if (s == cabinet(i).id) return i; return voice(amp).cab; }

// second-order filters by the usual formulas, b0 b1 b2 a1 a2
struct Coef { double c[5] = {1, 0, 0, 0, 0}; };
enum Kind { HighPass, LowPass, Bell, LowShelf, HighShelf };
inline Coef filter(Kind k, double f, double q, double db, double sr) {
    const double w = 2 * 3.141592653589793 * std::min(f / sr, .47), cs = std::cos(w), al = std::sin(w) / (2 * q), A = std::pow(10., db / 40), r = 2 * std::sqrt(A) * al;
    double b0, b1, b2, a0, a1, a2;
    switch (k) {
        case HighPass: b0 = b2 = (1 + cs) / 2; b1 = -(1 + cs); a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
        case LowPass: b0 = b2 = (1 - cs) / 2; b1 = 1 - cs; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al; break;
        case Bell: b0 = 1 + al * A; b1 = a1 = -2 * cs; b2 = 1 - al * A; a0 = 1 + al / A; a2 = 1 - al / A; break;
        case LowShelf: b0 = A * ((A + 1) - (A - 1) * cs + r); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - r);
                       a0 = (A + 1) + (A - 1) * cs + r; a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - r; break;
        default: b0 = A * ((A + 1) + (A - 1) * cs + r); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - r);
                 a0 = (A + 1) - (A - 1) * cs + r; a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - r; break;
    }
    Coef o; o.c[0] = b0 / a0; o.c[1] = b1 / a0; o.c[2] = b2 / a0; o.c[3] = a1 / a0; o.c[4] = a2 / a0;
    return o;
}
// the three tone dials (0..100, 50 the amp as it is): 12 dB either way
constexpr int kTone = 3, kCab = 6;
inline double toneDb(double dial) { return (dial - 50) * .24; }
inline void tone(const Voice& v, double low, double mid, double high, double sr, Coef* o) {
    o[0] = filter(LowShelf, v.lf, .6, v.l0 + v.back + toneDb(low), sr);
    o[1] = filter(Bell, v.mf, .6, v.m0 + toneDb(mid), sr);
    o[2] = filter(HighShelf, v.hf, .6, v.h0 + toneDb(high), sr);
}
// the cabinet with a microphone before it: 0 at the middle of the cone, bright, to 100 at its edge, dark
inline void cab(const Cabinet& k, double mic, double sr, Coef* o) {
    const double m = std::min(1., std::max(0., mic / 100)), lp = k.lp * std::pow(2., .45 - 1.05 * m);
    o[0] = filter(HighPass, k.hp, .8, 0, sr);
    o[1] = filter(Bell, k.rf, 1.1, k.rdb + 1.5 * m, sr);
    o[2] = filter(Bell, k.df, .9, k.ddb, sr);
    o[3] = filter(Bell, k.pf * (1.1 - .25 * m), 1.2, k.pdb + 1.5 - 6.5 * m, sr);
    o[4] = filter(LowPass, lp, .54, 0, sr);
    o[5] = filter(LowPass, lp, 1.31, 0, sr);
}
inline double loudness(const Voice& v, double drive) {
    const double x = std::min(100., std::max(0., drive)) / 25; const int i = std::min(3, (int)x);
    return v.level[i] + (v.level[i + 1] - v.level[i]) * (x - i);
}

}  // namespace amp
}  // namespace al
