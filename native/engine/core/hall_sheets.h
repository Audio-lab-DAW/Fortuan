// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The plate's five sheets and its swell in numbers (dev_hall.h). A file of its own because the device's picture
// (native/app/devices/fx_pics_plate.cpp) stands on the same numbers.
#pragma once
#include <algorithm>
#include <string>

namespace al {
namespace hall {

// The five sheets. steel is what Plate always was.
struct Sheet { double span, top, topDb, swing, bend; int stages; double vol; };
inline const Sheet& sheet(int i) {
    static const Sheet S[5] = {{1, 1, 1, 1, 0, 0, 1}, {.66, .95, .8, .7, .35, 8, .68}, {.8, 1.6, .7, .5, .72, 20, .9}, {1.45, .55, 1.1, 1.7, .5, 12, 1.25}, {1.15, 2.6, .35, 2.2, .2, 6, 1}};
    return S[i < 0 || i > 4 ? 0 : i];
}
inline int sheetOf(const std::string& s) { return s == "gold" ? 1 : s == "tin" ? 2 : s == "bronze" ? 3 : s == "glass" ? 4 : 0; }
inline double swellSec(double swell, double decay) { return swell * std::min(decay * .55, 2.6); }

}  // namespace hall
}  // namespace al
