// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the small line at the right end of a clip's name strip (clip_info.h).
#include "arrange/clip_info.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arrange/draw_util.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPathUtils.h"
#include "include/core/SkRRect.h"

namespace fn::ui {

namespace {
constexpr float kSize = 8.6f;                     // the letters; the name has 9.6
constexpr float kPicW = 13, kPicH = 10;           // every picture's box
constexpr float kGap = 5, kPicGap = 4;            // beside the point between two parts; between two pictures of changes
const char* const kPoint = "\xC2\xB7";
// what was changed: the level amber, the time (warp, backwards) blue, the pitch violet, each on a dark chip so that it reads on every colour
constexpr SkColor kLevel = 0xffefae4a, kTime = 0xff74abff, kPitch = 0xffba97ff, kChip = 0xd00b0c0e;  // colour: the same in every theme, on their own dark chip
constexpr float kChipPad = 2.5f, kChipH = 12, kChipGap = 3;

SkPath stroked(SkPathBuilder& b, float w) {
  SkPaint p = lineP(SK_ColorBLACK, w);
  p.setStrokeCap(SkPaint::kRound_Cap);
  return skpathutils::FillPathWithPaint(b.detach(), p);
}
// The pictures, each one path, so that a see-through ink has the same strength everywhere in it
const SkPath& notesPic() {  // three notes as they lie in the clip
  static const SkPath p = [] {
    SkPathBuilder b;
    for (const SkPoint at : {SkPoint{0, 6.6f}, SkPoint{3.6f, 3.8f}, SkPoint{8, 1}}) b.addRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(at.x(), at.y(), 5, 2.2f), 0.6f, 0.6f));
    return b.detach();
  }();
  return p;
}
const SkPath& wavePic() {
  static const SkPath p = [] {
    SkPathBuilder b;
    const float h[] = {3, 8, 5, 9, 4};
    for (int i = 0; i < 5; ++i) b.addRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(0.5f + i * 2.6f, 5 - h[i] / 2, 1.4f, h[i]), 0.7f, 0.7f));
    return b.detach();
  }();
  return p;
}
const SkPath& warpPic() {  // a wave and a warp marker
  static const SkPath p = [] {
    SkPathBuilder w;
    w.moveTo(0.5f, 5);
    w.cubicTo(1.5f, 1, 2.5f, 1, 3.5f, 5);
    w.cubicTo(4.5f, 9, 5.5f, 9, 6.5f, 5);
    SkPathBuilder b(stroked(w, 1.1f));
    b.addPolygon({{{7.6f, 0.5f}, {11.4f, 0.5f}, {11.4f, 1.3f}, {10, 3.4f}, {10, 9}, {9, 9}, {9, 3.4f}, {7.6f, 1.3f}}}, true);
    return b.detach();
  }();
  return p;
}
const SkPath& backPic() {
  static const SkPath p = [] {
    SkPathBuilder b;
    for (const float x : {1.f, 7.f}) b.addPolygon({{{x + 5, 1}, {x + 5, 9}, {x, 5}}}, true);
    return b.detach();
  }();
  return p;
}
const SkPath& pitchPic() {  // a pitch line with a dot on it
  static const SkPath p = [] {
    SkPathBuilder l;
    l.moveTo(0.6f, 8);
    l.cubicTo(2.6f, 8, 2.6f, 5, 4.6f, 5);
    l.cubicTo(6.6f, 5, 6.6f, 2, 8.6f, 2);
    l.lineTo(12.2f, 2);
    SkPathBuilder b(stroked(l, 1.2f));
    b.addCircle(4.6f, 5, 1.3f);
    return b.detach();
  }();
  return p;
}

struct Part {
  const SkPath* pic = nullptr;
  std::string text;
  float w = 0;
  bool change = false;
  SkColor colour = 0;  // of a change, on its chip
};
}  // namespace

std::string clipBarsText(double bars) {
  char t[32];
  const double b = std::round(bars * 100) / 100;
  std::snprintf(t, sizeof t, "%g %s", b, b == 1 ? "bar" : "bars");
  return t;
}
std::string clipGainText(double db) {
  const double g = std::round(db * 10) / 10;
  if (g == 0) return {};
  char t[32];
  std::snprintf(t, sizeof t, "%s%g dB", g < 0 ? "\xE2\x88\x92" : "+", std::fabs(g));
  return t;
}

void drawClipInfo(SkCanvas* c, const Ctx& x, const ClipInfo& i, float right, float mid, float room, SkColor ink) {
  Part all[7];
  int n = 0;
  const float point = textW(x, kPoint, kSize);
  auto pad = [&](SkColor colour) { return colour && !i.quiet ? 2 * kChipPad : 0.f; };
  auto say = [&](std::string t, bool change, SkColor colour) { if (!t.empty()) { all[n].w = textW(x, t, kSize) + pad(colour); all[n].text = std::move(t); all[n].colour = colour; all[n++].change = change; } };
  auto draw = [&](const SkPath& p, bool change, SkColor colour) { all[n].pic = &p; all[n].w = kPicW + pad(colour); all[n].colour = colour; all[n++].change = change; };
  // two chips stand side by side, as two pictures of changes do; everything else has a point between
  auto between = [&](const Part& a, const Part& b) { return a.change && b.change && !i.quiet ? kChipGap : a.change && b.change && a.pic && b.pic ? kPicGap : 2 * kGap + point; };
  float w = 0;
  for (int less = i.open ? 0 : 1;; ++less) {  // what goes when room is short: the length, the changes, the mark, the count
    if (less > 3) return;
    for (int k = 0; k < n; ++k) all[k] = Part();
    n = 0;
    if (less < 3) draw(i.midi ? notesPic() : wavePic(), false, 0);
    if (less < 2) {
      say(clipGainText(i.gain), true, kLevel);
      if (i.warp) draw(warpPic(), true, kTime);
      if (i.rev) draw(backPic(), true, kTime);
      if (i.pitch) draw(pitchPic(), true, kPitch);
    }
    if (less < 1) say(clipBarsText(i.bars), false, 0);
    if (i.repeats > 1) say("\xC3\x97" + std::to_string(i.repeats), false, 0);
    w = 0;
    for (int k = 0; k < n; ++k) w += all[k].w + (k ? between(all[k - 1], all[k]) : 0);
    if (n && w <= room) break;
  }
  const SkMatrix m = c->getLocalToDeviceAs3x3();
  const float s = m.getScaleX() > 0 ? m.getScaleX() : 1, ty = m.getTranslateY();
  auto pixY = [&](float v) { return (std::round(v * s + ty) - ty) / s; };
  auto pixX = [&](float v) { return (std::round(v * s + m.getTranslateX()) - m.getTranslateX()) / s; };
  const float foot = mid + kSize * 0.36f;  // the letters' baseline: figures and capitals stand in the middle
  const SkPaint fill = fillP(ink);
  float at = right - w;
  for (int k = 0; k < n; ++k) {
    const Part& p = all[k];
    if (k) {
      const float g = between(all[k - 1], p);
      if (g > kPicGap + 1e-3f && !(all[k - 1].change && p.change && !i.quiet)) textAt(c, x, kPoint, at + kGap, foot, kSize, withAlpha(ink, SkColorGetA(ink) / 255.f * 0.6f));
      at += g;
    }
    const bool chip = p.colour && !i.quiet;
    // the chip and its sign come and go with the line's own ink (the name strip fades on a low clip)
    const float has = std::min(1.f, SkColorGetA(ink) / 255.f / 0.68f);
    if (chip) c->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(pixX(at), pixY(mid - kChipH / 2), p.w, kChipH), 2, 2), fillP(withAlpha(kChip, SkColorGetA(kChip) / 255.f * has)));
    const float in = chip ? at + kChipPad : at;
    if (p.pic) {
      SkAutoCanvasRestore back(c, true);
      c->translate(pixX(in), pixY(mid - kPicH / 2));
      c->drawPath(*p.pic, chip ? fillP(withAlpha(p.colour, has)) : fill);
    } else {
      textAt(c, x, p.text, in, foot, kSize, chip ? withAlpha(p.colour, has) : ink);
    }
    at += p.w;
  }
}

}  // namespace fn::ui
