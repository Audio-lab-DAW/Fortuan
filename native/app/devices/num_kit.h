// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the numbers inside the pictures of Move, Distort, Widen, Chop and the plate (Ilja, 28 Dec 2026: "maybe have some
// numbers as well in the visuals"). Flat: no gradient, no light. One colour for each kind of number: blue time, violet pitch, amber level.
#pragma once
#include "devices/live_kit.h"

namespace fn::dev::pic {
namespace num {
constexpr SkColor kTime = 0xff6aa8ff, kPitch = 0xffb79cf7, kLevel = 0xffe7ba5a, kQuietInk = 0xff8d8e91;  // colour: the kinds' colours on the pictures' dark ground
inline SkColor well() { return wellGround(0xff15171b); }

inline std::string db(double d) { return d < -48 ? "silent" : d < -.5 ? fmt("\xE2\x88\x92%.0f dB", -d) : d > .5 ? fmt("+%.0f dB", d) : "0 dB"; }
inline std::string hz(double f) { return f < 1000 ? fmt("%.0f Hz", f) : fmt("%.1f kHz", f / 1000); }
inline std::string ms(double s) { return s < 1 ? fmt("%.0f ms", s * 1000) : fmt(std::fabs(s - std::round(s)) < .005 ? "%.0f s" : "%.2f s", s); }
inline std::string up(double v, const char* unit) { return v == 0 ? std::string("same pitch") : fmt(v > 0 ? "+%.0f %s" : "\xE2\x88\x92%.0f %s", std::fabs(v), unit); }

// a number on a plate of its own, so it can be read over anything. align 0: from x, 2: up to x
inline void chip(SkCanvas* c, const PicArgs& a, const std::string& s, float x, float y, SkColor col, int align = 0) {
  if (!a.text) return;
  const float w = 6 * (float)s.size() * .82f + 8;
  const float l = align == 2 ? x - w : align == 1 ? x - w / 2 : x;
  c->drawRRect(cornered(SkRect::MakeXYWH(l, y - 7.5f, w, 15), 3), fill(well()));
  text(c, a, s, l + w / 2, y + 3.5f, col, 10, 1);
}
// a name over its number
inline void cell(SkCanvas* c, const PicArgs& a, const char* name, const std::string& v, float x, float y, SkColor col) {
  text(c, a, name, x, y - 13, kQuietInk, 9, 1);
  text(c, a, v, x, y, col, 11, 1, true);
}
// an arrow head at (x, y): dir 0 right, 1 up, 2 left, 3 down
inline void head(SkCanvas* c, float x, float y, int dir, SkColor col, float r = 4) {
  static constexpr float kX[4] = {1, 0, -1, 0}, kY[4] = {0, -1, 0, 1};
  const float dx = kX[dir], dy = kY[dir];
  SkPathBuilder b;
  b.moveTo(x, y).lineTo(x - 1.7f * r * dx - r * dy, y - 1.7f * r * dy + r * dx).lineTo(x - 1.7f * r * dx + r * dy, y - 1.7f * r * dy - r * dx).close();
  c->drawPath(b.detach(), fill(col));
}
}  // namespace num
}  // namespace fn::dev::pic
