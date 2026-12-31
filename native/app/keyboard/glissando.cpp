// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "keyboard/glissando.h"

#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace fn::ui {

float Glissando::place(float u, float late) { return std::clamp((u - late * 0.66f) / 0.34f, 0.f, 1.f); }

void Glissando::paintOverlay(SkCanvas* c, const Ctx&) {
  if (!running()) return;
  const float u = fSec / (float)(fIn ? fTimes.in : fTimes.out);
  if (u >= 1 || !snapshot(c, false)) return;
  const SkRect r = fFrom;
  const SkPoint o{winRect().left(), winRect().top()};
  const float kx = fImg->width() / r.width(), h = r.height(), w = r.width() / kKeys;
  const bool below = fTo.centerY() > r.centerY();  // the button is under the window: the keys come down onto it, else they come up
  const float start = std::clamp((fTo.centerX() - r.left()) / w, 0.f, (float)kKeys);
  float most = 0;
  for (int i = 0; i < kKeys; ++i) most = std::max(most, std::fabs(i + 0.5f - start));
  SkAutoCanvasRestore ar(c, true);
  c->translate(-o.x(), -o.y());
  for (int i = 0; i < kKeys; ++i) {
    const float late = std::fabs(i + 0.5f - start) / most, k = place(u, late), at = fIn ? 1 - k : k;
    if (at <= 0) continue;
    const float left = 1 - at, off = -left * left * h * 0.3f + (at < 1 ? kDip * std::sin(3.14159265f * at * at) : 0);
    // whole pixels between two keys: no seam shows in a key that stands
    const float x0 = i ? std::round(r.left() + i * w) : r.left(), x1 = i + 1 < kKeys ? std::round(r.left() + (i + 1) * w) : r.right();
    SkPaint p;
    p.setAlphaf(std::min(1.f, at * 1.8f));
    c->drawImageRect(fImg, SkRect::MakeLTRB((x0 - r.left()) * kx, 0, (x1 - r.left()) * kx, (float)fImg->height()), SkRect::MakeXYWH(x0, r.top() + (below ? off : -off), x1 - x0, h),
                     SkSamplingOptions(SkFilterMode::kLinear), &p, SkCanvas::kStrict_SrcRectConstraint);
  }
}

}  // namespace fn::ui
