// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: shaking the pointer from side to side makes it big for a moment, so it is found again (Ilja's pick PS2, 27 Dec 2026).
#pragma once
#include <cmath>

namespace fn::platform {

class Shake {
 public:
  // one movement, in points, `t` in seconds. true = it is big now, or gets big with this one
  bool moved(float x, float y, double t) {
    if (t - fLast > 0.15) { fTurns = 0; fWay = 0; }  // a rest: from the start
    const float dx = x - fX, dy = y - fY;
    fX = x; fY = y; fLast = t;
    if (dx == 0 || std::fabs(dx) < std::fabs(dy) * 0.6f) return big(t);
    if ((dx > 0) == (fWay > 0)) fWay += dx;
    else {
      if (std::fabs(fWay) > 140) {  // a wide stroke ended (45 and four of them came up by accident with a quick mouse: Ilja, 28 Dec 2026)
        if (!fTurns || t - fTurned > 0.25) { fTurns = 0; }
        ++fTurns;
        fTurned = t;
        if (fTurns >= 6) fUntil = t + 0.6;
      }
      fWay = dx;
    }
    return big(t);
  }
  void stop() { fTurns = 0; fUntil = -1; }
  bool big(double t) const { return t < fUntil; }
  double left(double t) const { return t < fUntil ? fUntil - t : -1; }  // seconds until it is small again, -1 = it is

 private:
  float fX = 0, fY = 0, fWay = 0;
  double fLast = -1, fTurned = -1, fUntil = -1;
  int fTurns = 0;
};

}  // namespace fn::platform
