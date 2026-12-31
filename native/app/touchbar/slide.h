// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the slider that opens under a finger held on volume, screen light or key light (Ilja, 27 Dec 2026: "hold and
// slide just like in a normal touch bar"). The strip's own thread moves it (Strip::slide), so it stays under the finger while the
// window is busy with a heavy picture. Pixels of the strip.
#pragma once
#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace fn::tbar {

constexpr SkColor kFace = 0xff2a2c31, kFaceDown = 0xff62666f, kSign = 0xffe9ebef, kQuiet = 0xff8b9099, kGroove = 0xff121317;  // colour: the strip is black glass in every theme

struct Slide {
  int finger = 0, light = -1;      // light: (int)Light, -1 = the volume
  float x0 = 0, v0 = 0;            // where the finger was when it opened, and the value then: the handle starts under the finger
  float left = 0, right = 0;       // where 0 and 1 are; a line that is cut off by the glass's end is steeper there
  float high = 60, scale = 2;
  float clampX(float x) const { return std::clamp(x, left, right); }
  float value(float x) const {
    x = clampX(x);
    if (x <= x0) return x0 - left > 0.5f ? v0 * (x - left) / (x0 - left) : v0;
    return right - x0 > 0.5f ? v0 + (1 - v0) * (x - x0) / (right - x0) : v0;
  }
  SkIRect line() const { return SkRect::MakeLTRB(left - 3 * scale, 0, right + 3 * scale, high).roundOut(); }       // all that moves
  SkIRect between(float a, float b) const {                                                                       // what a move from a to b changes
    a = clampX(a), b = clampX(b);
    return SkRect::MakeLTRB(std::min(a, b) - 3 * scale, 0, std::max(a, b) + 3 * scale, high).roundOut();
  }
  void paint(SkCanvas* c, float x) const {
    const float at = std::round(clampX(x)), t = std::round(high / 2 - 3 * scale), b = std::round(high / 2 + 3 * scale);
    SkPaint p;
    const auto box = [&](float l, float up, float r, float low, SkColor col) { p.setColor(col); if (r > l) c->drawRect(SkRect::MakeLTRB(l, up, r, low), p); };
    const SkIRect q = line();
    box((float)q.left(), 0, (float)q.right(), high, kFace);
    box(std::round(left), t, at, b, kQuiet);
    box(at, t, std::round(right), b, kGroove);
    box(at - 2 * scale, 4 * scale, at + 2 * scale, high - 4 * scale, kSign);
  }
};

}  // namespace fn::tbar
