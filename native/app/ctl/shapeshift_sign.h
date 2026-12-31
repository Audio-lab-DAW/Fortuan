// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The player's sign, drawn on the pictured Push and beside its name (the name: kSongPadsName in song_pads.h). Ilja, 30 Dec 2026:
// name and sign may still change, so each stands in one place. The sign now: three pads and an open one (your shape, and the
// place for a variation).
#pragma once
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"

namespace fn::ctl {

inline void drawPlayerSign(SkCanvas* c, const SkRect& r, SkColor color) {
  const float s = r.width() / 20;
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(color);
  auto at = [&](float x, float y, float w) { return SkRRect::MakeRectXY(SkRect::MakeXYWH(r.left() + x * s, r.top() + y * s, w * s, w * s), s, s); };
  c->drawRRect(at(1, 1, 8), p);
  c->drawRRect(at(11, 1, 8), p);
  c->drawRRect(at(1, 11, 8), p);
  p.setStyle(SkPaint::kStroke_Style);
  p.setStrokeWidth(2 * s);
  c->drawRRect(at(12, 12, 6), p);
}

}  // namespace fn::ctl
