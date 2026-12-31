// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a dial's steps in the windows that make copies (window.cpp, window_fx.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

#include "copies/copies.h"
#include "core/ui/view.h"

namespace fn::copies {

// the steps of one dial: a dot each, the one where the dial stands now ringed. Drag, scroll or the arrow keys: more or fewer
class Dots : public ui::View {
 public:
  Dots(const Dial& d, std::function<void(int)> to) : fD(d), fTo(std::move(to)) {
    width(190).height(24);
    cursor = Cursor::SizeH;
    tip = "Steps: drag for more or fewer. More steps follow the dial more exactly, and need more space and time";
  }
  std::string describe() const override { return fD.d.label + ", " + std::to_string(fD.steps) + " steps"; }
  void paint(SkCanvas* c, const ui::Ctx& x) override {
    const float a = 10, z = bounds().width() - 10, y = bounds().height() / 2;
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(x.th.line);
    p.setStrokeWidth(2);
    c->drawLine(a, y, z, y, p);
    p.setColor(x.th.accent);
    for (int i = 0; i < fD.steps; ++i) c->drawCircle(a + (z - a) * (float)i / (float)(fD.steps - 1), y, 4, p);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.5f);
    p.setColor(x.th.ink);
    c->drawCircle(a + (z - a) * (float)fD.place(fD.d.def), y, 7, p);
  }
  bool pointer(const PointerEvent& e, SkPoint at) override {
    if (e.kind == PointerEvent::Down && e.button == 0) { fDown = true; fX = at.x(); fWas = fD.steps; return true; }
    if (e.kind == PointerEvent::Up) fDown = false;
    if (e.kind == PointerEvent::Move && fDown) set(fWas + (int)std::lround((at.x() - fX) / 16));
    return fDown;
  }
  bool scroll(const ScrollEvent& e, SkPoint) override {
    fRoll += e.dy;
    if (std::fabs(fRoll) >= 20) { set(fD.steps + (fRoll > 0 ? 1 : -1)); fRoll = 0; }
    return true;
  }

 private:
  void set(int n) {
    n = std::clamp(n, 2, kMostSteps);
    if (n == fD.steps) return;
    fD.steps = n;
    invalidate();
    fTo(n);
  }
  Dial fD;
  std::function<void(int)> fTo;
  bool fDown = false;
  float fX = 0, fRoll = 0;
  int fWas = 0;
};

}  // namespace fn::copies
