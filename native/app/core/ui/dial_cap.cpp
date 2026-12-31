// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "core/ui/dial_cap.h"

#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"

namespace fn::ui {
namespace {
constexpr float kTau = 6.2831853f;
constexpr int kN = 32;

float hit(float u) { return std::exp(-3.6f * u) * (0.86f + 0.14f * std::cos(u * 40)); }  // one hit that rings out, u 0..1

// the space between a line and its mirror image, u 0..1 from left to right, half(u) 0..1
template <class F> SkPath body(SkPoint o, float w, float h, F half) {
  SkPathBuilder b;
  for (int i = 0; i <= kN; ++i) {
    const float u = (float)i / kN;
    const SkPoint p{o.x() - w + 2 * w * u, o.y() - std::max(0.04f, half(u)) * h};
    if (i) b.lineTo(p); else b.moveTo(p);
  }
  for (int i = kN; i >= 0; --i) {
    const float u = (float)i / kN;
    b.lineTo({o.x() - w + 2 * w * u, o.y() + std::max(0.04f, half(u)) * h});
  }
  b.close();
  return b.detach();
}
template <class F> SkPath line(SkPoint o, float w, float h, F at) {
  SkPathBuilder b;
  for (int i = 0; i <= kN * 2; ++i) {
    const float u = (float)i / (kN * 2);
    const SkPoint p{o.x() - w + 2 * w * u, o.y() - at(u) * h};
    if (i) b.lineTo(p); else b.moveTo(p);
  }
  return b.detach();
}
}  // namespace

void drawCapPic(SkCanvas* c, CapPic pic, SkPoint o, float r, float v, SkColor on, SkColor off) {
  v = std::clamp(v, 0.f, 1.f);
  const float w = r * 0.64f, h = r * 0.52f;
  SkPaint f, s;
  f.setAntiAlias(true);
  f.setColor(on);
  s.setAntiAlias(true);
  s.setColor(on);
  s.setStyle(SkPaint::kStroke_Style);
  s.setStrokeWidth(std::max(1.2f, r * 0.1f));
  s.setStrokeJoin(SkPaint::kRound_Join);
  s.setStrokeCap(SkPaint::kRound_Cap);
  switch (pic) {
    case CapPic::None: return;
    case CapPic::Cut:
    case CapPic::Open: {
      const float at = 0.1f + 0.9f * v;
      const bool cut = pic == CapPic::Cut;
      f.setColor(off);
      c->drawPath(body(o, w, h, hit), f);
      f.setColor(on);
      if (cut) c->drawPath(body(o, w, h, [&](float u) { return std::min(hit(u), at); }), f);
      else {  // open as long as the hit is louder than the value
        c->save();
        c->clipRect(SkRect::MakeLTRB(o.x() - w, o.y() - h, o.x() - w + 2 * w * std::clamp(-std::log(at) / 3.6f, 0.f, 1.f), o.y() + h));
        c->drawPath(body(o, w, h, hit), f);
        c->restore();
      }
      return;
    }
    case CapPic::Louder: c->drawPath(body(o, w, h, [&](float u) { return (0.15f + 0.85f * v) * hit(u); }), f); return;
    case CapPic::Drive: {
      const float g = 1 + 7 * v * v;
      c->drawPath(line(o, w, h * 0.85f, [&](float u) { return std::clamp(g * std::sin(kTau * 1.5f * u), -1.f, 1.f); }), s);
      return;
    }
    case CapPic::Filter: {
      const float at = 0.12f + 0.88f * v;
      c->drawPath(line(o, w, h * 0.9f, [&](float u) { return u < at ? 0.55f : std::max(-1.f, 0.55f - 22 * (u - at) * (u - at)); }), s);
      return;
    }
    case CapPic::Repeats: {
      const float keep = 0.25f + 0.7f * std::min(v, 1.f);
      float q = r * 0.2f, x = o.x() - w + q;
      for (int i = 0; i < 5 && q > r * 0.03f; ++i, q *= keep, x += r * 0.27f) c->drawCircle(x, o.y(), q, f);
      return;
    }
    case CapPic::Fall: {
      const float k = 9 - 8 * v;
      c->drawPath(body(o, w, h, [&](float u) { return std::exp(-k * u); }), f);
      return;
    }
    case CapPic::Rate: {
      const float n = 1 + 3 * v;
      c->drawPath(line(o, w, h * 0.7f, [&](float u) { return std::sin(kTau * n * u); }), s);
      return;
    }
    case CapPic::Swing: c->drawPath(line(o, w, h * v, [&](float u) { return std::sin(kTau * 1.5f * u); }), s); return;
  }
}

}  // namespace fn::ui
