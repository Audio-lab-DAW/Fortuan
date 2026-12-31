// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: two checks on a drawn window that need no picture and no AI (docs/bugs/README.md).
//   SoftProbe: straight edges that do not sit on whole device pixels, so they come out soft on a screen.
//   unreachable(): controls that are shown but cannot be clicked: something lies over them, or they are off the window.
#pragma once
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/ui/view.h"
#include "core/ui/widgets.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRRect.h"
#include "include/utils/SkNoDrawCanvas.h"
#include "text_probe.h"

namespace fn {

class SoftProbe : public SkNoDrawCanvas {
 public:
  SoftProbe() : SkNoDrawCanvas(8000, 5000) {}
  std::map<std::string, int> soft;  // the view that drew it -> how many edges
  int edges = 0;
  void begin(ui::Window& w) {
    fV = nullptr;
    w.probe = this;
    w.onPaint = [this](const ui::View* v) { if (v) fV = v; };
  }
  static void end(ui::Window& w) { w.probe = nullptr; w.onPaint = nullptr; }

 protected:
  void onDrawRect(const SkRect& r, const SkPaint& p) override { box(r, p); }
  void onDrawRRect(const SkRRect& r, const SkPaint& p) override { if (!r.isOval()) box(r.rect(), p); }
  void onDrawPoints(PointMode m, size_t n, const SkPoint pts[], const SkPaint& p) override {
    if (m == kPoints_PointMode) return;
    const float h = p.getStrokeWidth() / 2;
    for (size_t i = 0; i + 1 < n; i += m == kLines_PointMode ? 2 : 1) {
      const SkPoint a = pts[i], b = pts[i + 1];
      if (a.x() != b.x() && a.y() != b.y()) continue;  // a slant has soft pixels, as it should
      SkRect r = SkRect::MakeLTRB(std::min(a.x(), b.x()), std::min(a.y(), b.y()), std::max(a.x(), b.x()), std::max(a.y(), b.y()));
      const bool up = a.x() == b.x();
      r.outset(up ? h : 0, up ? 0 : h);
      look(r, p, up, !up);
    }
  }
  void onDrawPicture(const SkPicture* pic, const SkMatrix* m, const SkPaint*) override {
    this->save();
    if (m) this->concat(*m);
    pic->playback(this);
    this->restore();
  }

 private:
  void box(const SkRect& r, const SkPaint& p) {
    if (p.getStyle() == SkPaint::kFill_Style) return look(r, p, true, true);
    const float h = p.getStrokeWidth() / 2;
    if (h <= 0) return;
    look(r.makeOutset(h, h), p, true, true);
    look(r.makeInset(h, h), p, true, true);
  }
  void look(const SkRect& r, const SkPaint& p, bool sides, bool ends) {
    const SkMatrix M = this->getLocalToDeviceAs3x3();
    if (!p.isAntiAlias() || p.getAlphaf() < 0.05f || p.getMaskFilter() || p.getImageFilter() || !M.isScaleTranslate()) return;
    const SkRect d = M.mapRect(r), clip = SkRect::Make(this->getDeviceClipBounds());
    if (d.width() <= 0 || d.height() <= 0 || !SkRect::Intersects(d, clip)) return;
    auto edge = [&](float at, float lo, float hi, float len) {
      if (at <= lo || at >= hi || len < 3) return;
      ++edges;
      if (std::fabs(at - std::round(at)) > 0.02f) ++soft[TextProbe::pathOf(fV)];
    };
    if (sides) for (float x : {d.left(), d.right()}) edge(x, clip.left(), clip.right(), d.height());
    if (ends) for (float y : {d.top(), d.bottom()}) edge(y, clip.top(), clip.bottom(), d.width());
  }
  const ui::View* fV = nullptr;
};

// Every control of the layer in front (else of the main view) whose middle belongs to something else.
inline std::vector<Finding> unreachable(ui::Window& w) {
  std::vector<Finding> out;
  const auto layers = w.layers();
  const ui::View* top = layers.empty() ? w.root() : layers.back();
  const SkRect win = SkRect::MakeWH(w.size().width(), w.size().height());
  auto within = [](const ui::View* v, const ui::View* of) { for (; v; v = v->parent()) if (v == of) return true; return false; };
  std::function<void(const ui::View*, SkRect)> go = [&](const ui::View* v, SkRect room) {
    if (v->hidden()) return;
    if (v->scrolls && !room.intersect(v->winRect())) return;
    const SkRect r = v->winRect();
    if (v != top && v->canFocus() && v->enabled() && r.width() > 1 && r.height() > 1) {
      const SkPoint c{r.centerX(), r.centerY()};
      const bool seen = room.contains(c.x(), c.y());
      if (!win.contains(c.x(), c.y())) { if (seen) out.push_back({"off the window", v->describe(), TextProbe::pathOf(v->parent()), r}); }
      else if (seen) {
        const ui::View* h = w.viewAt(c);
        if (!h || (!within(h, v) && !within(v, h))) out.push_back({"covered", v->describe(), TextProbe::pathOf(v->parent()) + " by " + (h ? TextProbe::pathOf(h) : "nothing"), r});
      }
    }
    for (auto& k : v->children()) go(k.get(), room);
  };
  // what a scroll view hides on purpose is no fault: `room` is what its window shows
  if (top) go(top, SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f));
  return out;
}

}  // namespace fn
