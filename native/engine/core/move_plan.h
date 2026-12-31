// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Where Move's mover wants to be (dev_move.h): from its settings and the song's place alone, so the engine and the device's picture
// work out the same way, and an export is what was heard. No audio in here.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>

namespace al {
namespace move {

enum { Wave, Steps, Loud, Hits, Chance };
inline int driverOf(const std::string& d) { return d == "steps" ? Steps : d == "loud" ? Loud : d == "hits" ? Hits : d == "chance" ? Chance : Wave; }
constexpr double kSteps[8] = {100, 20, 70, 20, 100, 40, 10, 60};   // a new device's steps
constexpr double kNote[8] = {.25, 1. / 3, .5, .75, 1, 2, 4, 8};
inline double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline double noteBeats(const std::string& s) { static const char* const N[8] = {"1/16", "1/8T", "1/8", "1/8d", "1/4", "1/2", "1", "2"}; for (int i = 0; i < 8; i++) if (s == N[i]) return kNote[i]; return 1; }
inline double chance(long long st) { uint32_t h = (uint32_t)st * 2654435761u + 0x9E3779B9u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return h / 4294967296.0; }
// the phaser's middle gap at the mover's place m; the other two lie at kGaps times it
constexpr double kGaps[3] = {.268, 1, 3.732};
inline double gapHz(double amount, double m) { return 700 * std::exp2(amount * 2.2 * m); }
// the step (or half wave) `beat` lies in and how far into it; swing (0 to 1/3) makes every second one come late
struct At { long long step; double in; };
inline At at(double beat, double note, double swing) {
    const double two = std::floor(beat / (2 * note) + 1e-9), q = beat / note - two * 2, sw = 1 + swing, u = q < sw ? q / sw : 1 + (q - sw) / (1 - swing);
    return {(long long)two * 2 + (u >= 1), u >= 1 ? u - 1 : u};
}
// from -1 to 1. Wave, Steps and Chance only: loudness and hits come from the sound
inline double goal(int drv, double beat, double note, double swing, double edge, const double* pat) {
    const At a = at(beat, note, swing);
    if (drv == Steps) return pat[((a.step % 8) + 8) % 8] * 2 - 1;
    if (drv == Chance) return chance(a.step) * 2 - 1;
    double q = std::sin((a.in + (a.step & 1)) * M_PI); const double z = (1 - edge) * 5; if (z >= .1) q = std::tanh(q * (1 + z)) / std::tanh(1 + z);
    return q;
}

}  // namespace move
}  // namespace al
