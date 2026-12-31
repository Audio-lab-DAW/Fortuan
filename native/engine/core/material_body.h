// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What Material (dev_matr.h) is made of: the tones a struck thing of each material rings with. A file of its own because the
// device's picture (native/app/devices/fx_pics_matr.cpp) draws the same numbers.
#pragma once
#include <cmath>
#include <string>

namespace al {
namespace matr {

constexpr int kModes = 16;
struct Body { double base, t60, damp, ratio[kModes]; };   // base: Hz of the first tone at Size 0; t60: its ring at Ring 50; damp: Hz where ring is halved
inline const Body& body(int i) {
    static const Body B[5] = {
        {180, .28, 900, {1, 2.57, 4.2, 5.93, 8.31, 10.2, 11.9, 13.8, 16.4, 19.1, 22.7, 26.0, 29.9, 34.6, 39.2, 45.1}},        // Wood
        {210, 1.6, 5200, {1, 1.58, 2.76, 3.91, 5.40, 6.72, 8.93, 10.8, 13.34, 15.9, 18.64, 21.3, 24.8, 28.9, 33.6, 39.1}},     // Metal
        {520, .95, 7000, {1, 1.51, 2.32, 2.98, 4.25, 5.12, 6.63, 7.9, 9.38, 10.9, 12.5, 14.4, 16.1, 18.2, 20.7, 23.3}},       // Glass
        {110, .22, 1500, {1, 1.59, 2.14, 2.30, 2.65, 2.92, 3.16, 3.50, 3.60, 4.06, 4.60, 5.13, 5.98, 7.10, 8.40, 9.90}},       // Skin
        {430, .09, 6500, {1, 1.27, 1.63, 1.91, 2.35, 2.71, 3.18, 3.62, 4.09, 4.66, 5.23, 5.90, 6.61, 7.45, 8.34, 9.37}}};      // Tin
    return B[i < 0 ? 0 : i > 4 ? 4 : i];
}
inline int bodyOf(const std::string& s) { return s == "metal" ? 1 : s == "glass" ? 2 : s == "skin" ? 3 : s == "tin" ? 4 : 0; }
inline double sizeRatio(double size) { return std::exp2(-size / 100.0); }        // how far the colour of the sound moves: bigger is lower
inline double modeHz(const Body& b, int m, double size) { return b.base * std::exp2(-1.2 * size / 100.0) * b.ratio[m]; }
inline double modeSecs(const Body& b, double hz, double ring) { return b.t60 * std::exp2((ring - 50) / 22.0) / (1 + hz / b.damp); }
inline double modeLevel(int m) { return 1.0 / (1 + .14 * m); }

}  // namespace matr
}  // namespace al
