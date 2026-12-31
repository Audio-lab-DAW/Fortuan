// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "arrange/fortuan_logo.h"

#include <algorithm>
#include <cmath>

#include "arrange/draw_util.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"

namespace fn::ui {

namespace {
// the logo's own measures (docs/brand/fortuan-logo.svg, a 1024 square): the pill, the end line, the wave inside the pill
constexpr float kPillL = 131, kPillR = 773, kTop = 317, kBot = 707, kBarL = 829, kMidY = 512;
constexpr float kAir = 0.9f, kTallest = 96 / 440.f, kOther = 80;  // the wave: air to the pill's ends in line widths, height by length
constexpr float kButton = 40;  // the Settings button's line (settings_mark.cpp)
// the dots of docs/brand/fortuan-logo-dots.svg in the same units: their line, radii, the gap in a group and between groups
constexpr float kDotY = 844, kDotR[3] = {27.7f, 40.1f, 58.1f}, kDotGap = 16.6f, kGroupGap = 44.3f, kDotMid = 474;
constexpr int kDotN[3] = {4, 2, 1};
constexpr float kPi = 3.14159265f;

float groupWidth(int g) { return kDotN[g] * 2 * kDotR[g] + (kDotN[g] - 1) * kDotGap; }
// the dots start so far left that the middle of the pair of dots is on kDotMid
float dotsLeft() { return kDotMid - groupWidth(1) / 2 - kGroupGap - groupWidth(0); }
float dotsRight() { return kDotMid + groupWidth(1) / 2 + kGroupGap + groupWidth(2); }

// the wave from its left end to the part `upTo` of its length: half a wave, one wave, two waves, each third half as tall
// `run` mixes it with a wave of one height that travels to the right
// `other` mixes it with the kept version (G1 of round 7: every third as tall as the others), which `at` moves along
SkPath wave(float line, float upTo, float run, float at, float other) {
  const float left = kPillL + line * (kAir + 0.5f), right = kPillR - line * (kAir + 0.5f), tall = (right - left) * kTallest;
  constexpr int kN = 288;  // 48 points for the tightest turns: fewer show as flats when the logo is large
  constexpr float kCycles[3] = {0.5f, 1, 2}, kTall[3] = {1, 0.5f, 0.25f};
  SkPathBuilder b;
  float phase = 0;
  const int n = std::clamp((int)std::lround(kN * upTo), 1, kN);
  for (int i = 0; i <= n; ++i) {
    const int third = std::min(2, i * 3 / kN);
    const float u = (float)i / kN, still = kTall[third] * (1 - other) * std::sin(phase) + kOther / tall * other * std::sin(phase - at * other);
    const SkPoint p{left + (right - left) * u, kMidY - tall * (run > 0 ? still + (0.85f * std::sin(u * kPi) * std::sin(u * 9 - at) - still) * run : still)};
    i ? b.lineTo(p) : b.moveTo(p);
    phase += 2 * kPi * kCycles[third] * 3 / kN;
  }
  return b.detach();
}
}  // namespace

SkColor logoGold(SkColor surface) {
  const int light = (SkColorGetR(surface) * 299 + SkColorGetG(surface) * 587 + SkColorGetB(surface) * 114) / 1000;
  return light > 140 ? 0xffc48a1c : 0xfff5c84c;  // colour: the logo's own gold, the same in every theme
}

LogoLook logoLook(SkColor surface, bool dots) {
  LogoLook k;
  k.pill = k.dot = pageC(0xfff4f6ff);
  k.bar = k.one = logoGold(surface);
  k.cut = surface;
  k.dots = dots;
  return k;
}

void drawFortuanLogo(SkCanvas* c, const SkRect& box, const LogoLook& k) {
  const float left = k.dots ? std::min(kPillL, dotsLeft()) : kPillL;
  const float right = std::max(kBarL + k.line + k.room, k.dots ? dotsRight() : 0.f);
  const float bottom = k.dots ? kDotY + kDotR[2] : kBot;
  const float half = std::max(k.mid - left, right - k.mid), tall = bottom - kTop;
  if (half <= 0 || box.isEmpty()) return;
  const float u = (k.unit > 0 ? k.unit : std::min(box.width() / (2 * half), box.height() / tall)) * k.scale;

  c->save();
  c->translate(box.centerX(), box.centerY());
  c->scale(u, u);
  c->translate(-k.mid, -(kTop + bottom) / 2);
  const float r = (kBot - kTop) / 2;
  c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(kPillL, kTop, kPillR, kBot), r, r), fillP(k.pill));
  c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(kBarL + k.barOut, kTop, kBarL + k.line + k.barOut, kBot), k.line / 2, k.line / 2), fillP(k.bar));
  const float o = std::clamp(k.other, 0.f, 1.f);
  if (o > 0) {  // the pill opens from its middle
    const float w = (kPillR - kPillL - 2 * k.line) * o, h = (kBot - kTop - 2 * k.line) * o, mx = (kPillL + kPillR) / 2;
    SkPaint hole = fillP(k.cut);
    if (k.punch) hole.setBlendMode(SkBlendMode::kClear);
    c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(mx - w / 2, kMidY - h / 2, w, h), h / 2, h / 2), hole);
  }
  auto part = [o](U8CPU a, U8CPU b) { return (U8CPU)std::lround(a + ((float)b - (float)a) * o); };
  const SkColor g = k.otherWave;
  SkPaint line = lineP(SkColorSetARGB(part(SkColorGetA(k.cut), SkColorGetA(g)), part(SkColorGetR(k.cut), SkColorGetR(g)), part(SkColorGetG(k.cut), SkColorGetG(g)),
                                      part(SkColorGetB(k.cut), SkColorGetB(g))), k.line);
  line.setAntiAlias(true);
  line.setStrokeCap(SkPaint::kRound_Cap);
  line.setStrokeJoin(SkPaint::kRound_Join);
  if (k.punch && o < 0.5f) line.setBlendMode(SkBlendMode::kClear);
  c->drawPath(wave(k.line, k.drawn, k.run, k.phase, o), line);
  if (k.dots) {
    float x = dotsLeft();
    for (int g = 0; g < 3; ++g) {
      for (int i = 0; i < kDotN[g]; ++i) { c->drawCircle(x + kDotR[g], kDotY, kDotR[g], fillP(g == 2 ? k.one : k.dot)); x += 2 * kDotR[g] + kDotGap; }
      x += kGroupGap - kDotGap;
    }
  }
  c->restore();
}

SkPath logoWave(float run, float phase, float other) { return wave(kButton, 1, run, phase, other); }

}  // namespace fn::ui
