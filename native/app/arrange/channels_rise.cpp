// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "arrange/channels_rise.h"

#include <algorithm>
#include <cmath>

#include "arrange/draw_util.h"
#include "include/core/SkCanvas.h"

namespace fn::ui {
namespace {
constexpr float kStagger = 0.5f;  // the last channel starts at half of the time
constexpr float kPush = 0.55f;    // about 1 % past its place
constexpr float kRoom = 14;       // so far under the edge it starts
}  // namespace

float ChannelsRise::place(float u, float away, bool in) {
  const float v = std::clamp((u - (in ? 1 - away : away) * kStagger) / (1 - kStagger), 0.f, 1.f);
  if (in) return 1 - std::pow(v, 2.6f);
  const float y = v - 1;
  return 1 + (kPush + 1) * y * y * y + kPush * y * y;
}

void ChannelsRise::paintOverlay(SkCanvas* c, const Ctx& x) {
  if (!running() || cuts.empty()) return;
  const float u = fSec / (float)(fIn ? fTimes.in : fTimes.out);
  if (u >= 1 || !snapshot(c, false)) return;
  const SkRect r = fFrom, bar = fTo;
  const bool up = bar.centerY() > r.centerY();  // the bar stands under the Mixer; else everything is upside down
  const float edge = up ? std::max(r.bottom(), bar.top()) : std::min(r.top(), bar.bottom());
  const float way = up ? edge - r.top() + kRoom : edge - r.bottom() - kRoom;
  float most = 1;
  for (const Cut& k : cuts) most = std::max(most, std::fabs((k.first + k.second) / 2 - bar.centerX()));
  const SkPoint o{winRect().left(), winRect().top()};
  SkAutoCanvasRestore ar(c, true);
  c->translate(-o.x(), -o.y());
  c->clipRect(up ? SkRect::MakeLTRB(r.left(), r.top() - 30, r.right(), edge) : SkRect::MakeLTRB(r.left(), edge, r.right(), r.bottom() + 30));
  const float kx = fImg->width() / r.width(), ky = fImg->height() / r.height();
  for (const Cut& k : cuts) {
    const float a = std::max(k.first, r.left()), z = std::min(k.second, r.right());
    if (z <= a) continue;
    const float at = place(u, std::fabs((k.first + k.second) / 2 - bar.centerX()) / most, fIn), off = (1 - at) * way;
    if (at <= 0) continue;
    if (at > 1) c->drawRect(up ? SkRect::MakeLTRB(a, r.bottom() + off - 1, z, r.bottom()) : SkRect::MakeLTRB(a, r.top(), z, r.top() + off + 1), fillP(x.th.panel));  // the gap the push leaves
    c->drawImageRect(fImg, SkRect::MakeLTRB((a - r.left()) * kx, 0, (z - r.left()) * kx, r.height() * ky), SkRect::MakeXYWH(a, r.top() + off, z - a, r.height()),
                     SkSamplingOptions(SkFilterMode::kLinear), nullptr, SkCanvas::kStrict_SrcRectConstraint);
  }
}

}  // namespace fn::ui
