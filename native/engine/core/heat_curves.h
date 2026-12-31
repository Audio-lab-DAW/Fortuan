// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What Distort (dev_heat.h) does to a level: its metals, how far Heat drives into them, how much Squash holds back. A file of its own
// because the device's picture (native/app/devices/fx_pics_heat.cpp) works with the same numbers.
#pragma once
#include <cmath>
#include <string>
#include "sat_curves.h"

namespace al {
namespace heat {

struct Metal { int curve; double bias, preF, preDb, postDb, lpHz; bool high; };   // preF: the corner of the shelf before the curve; postDb: the one after it
inline const Metal& metal(int i) {
    static const Metal M[5] = {
        {0, 0, 200, 0, 0, 20000, false},          // Clay: an even, soft bend
        {0, .32, 110, 5, -5, 20000, false},       // Iron: the lows bend first, a little uneven, as a transformer does
        {3, 0, 7000, 0, -5, 20000, true},         // Copper: bends early and slowly, and rounds the top off
        {2, 0, 3500, 6, -6, 20000, true},         // Glass: clean for long, then hard, the highs first
        {5, .35, 900, 3, -3, 7500, false}};       // Coal: uneven and dark
    return M[i < 0 ? 0 : i > 4 ? 4 : i];
}
inline int metalOf(const std::string& s) { static const char* const N[5] = {"clay", "iron", "copper", "glass", "coal"}; for (int i = 0; i < 5; i++) if (s == N[i]) return i; return 0; }
inline double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline double db2g(double d) { return std::exp(d * 0.11512925464970229); }
inline double driveOf(double heat01) { return heat01 <= 0 ? 0 : db2g(-24 + 57 * std::sqrt(heat01)); }   // what goes into the curve; 0: the curve is out
inline double squashDb(double levelDb, double sq) { const double th = -4 - 34 * sq, ov = levelDb - th; return ov > 0 ? -ov * (1 - 1 / (1 + 14 * sq)) : 0; }
// Soft highs (0 to 1): how much of what came in above 3.5 kHz may come out again, as power. 50 %: just as much; 100 %: 9 dB less
inline double softAllow(double s) { return db2g(2 * (s < .5 ? 30 * (.5 - s) : -18 * (s - .5))); }
inline double softFloor(double s) { return db2g(2 * (-20 - 10 * s)); }   // and always this much of the whole sound's power
// the gain that gives a noise of -18 dB (the squash hears it at about -12) back its loudness after squash and curve
inline double level(int m, double drive, double bias, double sq) {
    const double rms = .126, s = db2g(squashDb(-12, sq)); double a = 0, b = 0, w = 0;
    for (int i = -20; i <= 20; i++) { const double z = i * .2, p = std::exp(-z * z / 2), x = z * rms * s, y = drive > 0 ? sat::fN(m, x * drive + bias) : x; a += p * y; b += p * y * y; w += p; }
    a /= w; b /= w; return rms / std::sqrt(std::max(1e-9, b - a * a));
}

}  // namespace heat
}  // namespace al
