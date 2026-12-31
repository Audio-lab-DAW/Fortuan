// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a picture of Fortuan's own window for the feedback (see screenshot.h).
#include "feedback/screenshot.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "core/ui/theme.h"
#include "core/ui/view.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkRRect.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/encode/SkJpegEncoder.h"
#include "yoga/Yoga.h"

namespace fn::feedback {
namespace {
using namespace fn::ui;

constexpr int kWidest = 1600;           // pixels
constexpr size_t kBiggest = 480 * 1000;  // bytes; the server takes 700,000
constexpr float kBox = 6;               // points: less is a click

// The box, as the marquee looks: blue, a walking line round it, a square handle on every corner and side (Ilja, 28 Dec 2026:
// "like the marquee tool or like a transformer ... draw it, then resize it, and then you press take a screenshot on a button")
class Picker : public View {
 public:
  Picker(SkSize size, std::function<void(SkBitmap)> done) : fDone(std::move(done)) {
    movable = false;
    wholeWindow = true;
    dimsUnder = false;
    cursor = Cursor::Cross;
    width(size.width()).height(size.height());
    fBar = add<Box>(Box::Panel2, 10.f, true);
    fBar->padding(8, 8).gap(8);
    fBar->row().alignItems(1);
    YGNodeStyleSetPositionType(fBar->node(), YGPositionTypeAbsolute);
    fHint = fBar->add<Label>("Draw a box round what you mean", 2, Label::Ink);
    fHint->oneLine();
    fBar->add<Button>("Cancel", [this] { finish({}); });
    Button* go = fBar->add<Button>("Take screenshot", [this] { take(); });
    go->setOn(true);
    go->tip = "Enter. Without a box: whole window";
    fBar->setHidden(true);
  }
  bool tick(double now) override {
    if (!fImage) {
      if (++fFrames < 3) { invalidate(SkRect::MakeWH(1, 1)); return true; }  // what was closed for it is gone from the picture then
      fShot = window()->photo();
      if (fShot.empty()) { finish({}); return false; }
      fShot.setImmutable();
      fImage = SkImages::RasterFromBitmap(fShot);
      fBar->setHidden(false);
      place();
      invalidate();
      return false;
    }
    // the line walks a while after the last thing done, then stands (docs/perf/cpu-rules.md)
    if (fWalkUntil < 0) fWalkUntil = now + 8;
    if (fBox.isEmpty() || now >= fWalkUntil) return false;
    const int step = (int)(now * 10) % (int)(kDash + kGap);
    if (step != fPhase) { fPhase = step; edges(); }
    return true;
  }
  void paint(SkCanvas* c, const Ctx& x) override {
    if (!fImage) return;
    const SkRect all = bounds();
    c->drawImageRect(fImage, all, SkSamplingOptions(SkFilterMode::kLinear));
    SkPaint dim;
    dim.setColor(0x80000000);  // colour: a veil over the picture, in every theme
    c->save();
    if (!fBox.isEmpty()) c->clipRect(fBox, SkClipOp::kDifference);
    c->drawRect(all, dim);
    c->restore();
    if (fBox.isEmpty()) return;
    SkPaint line;
    line.setStyle(SkPaint::kStroke_Style);
    line.setStrokeWidth(1);
    line.setColor(x.th.accent);
    c->drawRect(fBox, line);
    const SkScalar on[] = {kDash, kGap};
    line.setAntiAlias(true);
    line.setStrokeWidth(2);
    line.setColor(SkColorSetRGB(0xd0, 0xe0, 0xff));  // colour: the marquee's walking line, on any picture
    line.setPathEffect(SkDashPathEffect::Make({on, 2}, (float)fPhase));
    c->drawRect(fBox, line);
    SkPaint face, edge;
    face.setColor(0xff14171c);  // colour: the dark handle with a white edge of the marquee
    edge.setStyle(SkPaint::kStroke_Style);
    edge.setStrokeWidth(1.2f);
    edge.setAntiAlias(true);
    edge.setColor(SK_ColorWHITE);
    for (int g : kHandles) {
      const SkPoint p = at(g);
      const SkRect r = SkRect::MakeLTRB(p.x() - kKnob, p.y() - kKnob, p.x() + kKnob, p.y() + kKnob);
      c->drawRect(r, face);
      c->drawRect(r.makeInset(0.6f, 0.6f), edge);
    }
  }
  Cursor cursorAt(SkPoint p, uint32_t) const override {
    const int g = fDrag ? fDrag : grab(p);
    if (g == kMove) return Cursor::Move;
    if (g == Left || g == Right) return Cursor::SizeH;
    if (g == Top || g == Bottom) return Cursor::SizeV;
    if (g && g != kNew) return Cursor::Grab;
    return Cursor::Cross;
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (!fImage) return true;
    if (!fDrag && !fBar->hidden() && fBar->frame().contains(p.x(), p.y())) return true;  // the bar is not the picture
    p = {std::clamp(p.x(), 0.f, bounds().width()), std::clamp(p.y(), 0.f, bounds().height())};
    if (e.kind == PointerEvent::Down) {
      if (e.button != 0) return true;
      fDrag = grab(p);
      if (fDrag == kMove && e.clicks == 2) { fDrag = 0; take(); return true; }
      fFrom = p;
      fWas = fBox;
      if (fDrag == kNew) fBox.setEmpty();
      invalidate();
    } else if (e.kind == PointerEvent::Move && fDrag) {
      drag(p);
    } else if (e.kind == PointerEvent::Up && fDrag) {
      drag(p);
      if (fBox.width() < kBox || fBox.height() < kBox) fBox = fDrag == kNew ? SkRect::MakeEmpty() : fWas;  // a click draws nothing
      fDrag = 0;
      fWalkUntil = -1;
      place();
      invalidate();
      animate();
    }
    return true;
  }
  bool scroll(const ScrollEvent&, SkPoint) override { return true; }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override {
    if (e.down && e.key == Key::Escape) finish({});
    else if (e.down && e.key == Key::Enter) take();
    return true;  // nothing in the song is changed by a key now
  }
  bool text(const TextEvent&) override { return true; }
  std::string describe() const override { return "Screenshot"; }

 private:
  enum { Left = 1, Right = 2, Top = 4, Bottom = 8, kMove = 16, kNew = 32 };
  static constexpr int kHandles[8] = {Left | Top, Top, Right | Top, Right, Right | Bottom, Bottom, Left | Bottom, Left};
  static constexpr float kKnob = 4.5f, kReach = 9, kDash = 6, kGap = 5;

  SkPoint at(int g) const {
    return {g & Left ? fBox.left() : g & Right ? fBox.right() : fBox.centerX(), g & Top ? fBox.top() : g & Bottom ? fBox.bottom() : fBox.centerY()};
  }
  int grab(SkPoint p) const {
    if (fBox.isEmpty()) return kNew;
    int best = 0;
    float d = kReach;
    for (int g : kHandles)
      if (const float q = std::max(std::fabs(p.x() - at(g).x()), std::fabs(p.y() - at(g).y())); q <= d) { d = q; best = g; }
    if (best) return best;
    return fBox.contains(p.x(), p.y()) ? kMove : kNew;
  }
  void drag(SkPoint p) {
    SkRect r = fWas;
    if (fDrag == kNew) r = SkRect::MakeLTRB(fFrom.x(), fFrom.y(), p.x(), p.y());
    else if (fDrag == kMove)
      r.offset(std::clamp(p.x() - fFrom.x(), -fWas.left(), bounds().width() - fWas.right()),
               std::clamp(p.y() - fFrom.y(), -fWas.top(), bounds().height() - fWas.bottom()));
    else {
      if (fDrag & Left) r.fLeft = p.x();
      if (fDrag & Right) r.fRight = p.x();
      if (fDrag & Top) r.fTop = p.y();
      if (fDrag & Bottom) r.fBottom = p.y();
    }
    r.sort();
    if (r == fBox) return;
    fBox = r;
    place();
    invalidate();
  }
  // the buttons stand under the box, over it where there is no room, and in it when neither has; at the top without a box
  void place() {
    const bool none = fBox.isEmpty();
    if (fHint->hidden() == none) fHint->setHidden(!none);
    const float w = fBar->frame().width() > 0 ? fBar->frame().width() : (none ? 470.f : 240.f), h = fBar->frame().height() > 0 ? fBar->frame().height() : 42.f;
    float x = none ? (bounds().width() - w) / 2 : fBox.right() - w, y = 60;
    if (!none) {
      y = fBox.bottom() + 12;
      if (y + h > bounds().height() - 6) y = fBox.top() - 12 - h;
      if (y < 6) y = fBox.bottom() - 12 - h;
    }
    YGNodeStyleSetPosition(fBar->node(), YGEdgeLeft, std::clamp(x, 6.f, std::max(6.f, bounds().width() - w - 6)));
    YGNodeStyleSetPosition(fBar->node(), YGEdgeTop, std::clamp(y, 6.f, std::max(6.f, bounds().height() - h - 6)));
    fBar->relayout();
  }
  void edges() {  // only the strips under the line: the rest of the picture stands
    for (const SkRect& r : {SkRect::MakeLTRB(fBox.left(), fBox.top(), fBox.right(), fBox.top()), SkRect::MakeLTRB(fBox.left(), fBox.bottom(), fBox.right(), fBox.bottom()),
                            SkRect::MakeLTRB(fBox.left(), fBox.top(), fBox.left(), fBox.bottom()), SkRect::MakeLTRB(fBox.right(), fBox.top(), fBox.right(), fBox.bottom())})
      invalidate(r.makeOutset(kKnob + 1, kKnob + 1));
  }
  void take() {
    if (!fImage) return;
    finish(fBox.isEmpty() ? fShot : cut(fBox));
  }
  SkBitmap cut(const SkRect& r) const {
    const float kx = fShot.width() / bounds().width(), ky = fShot.height() / bounds().height();
    SkIRect px = SkRect::MakeLTRB(r.left() * kx, r.top() * ky, r.right() * kx, r.bottom() * ky).round();
    SkBitmap part;
    if (!px.intersect(SkIRect::MakeSize(fShot.dimensions())) || !fShot.extractSubset(&part, px)) return fShot;
    return part;
  }
  void finish(SkBitmap b) {
    if (!fDone) return;
    const auto done = std::exchange(fDone, nullptr);
    window()->closeLayer(this);
    done(std::move(b));
  }
  std::function<void(SkBitmap)> fDone;
  Box* fBar = nullptr;
  Label* fHint = nullptr;
  SkBitmap fShot;
  sk_sp<SkImage> fImage;
  SkRect fBox = SkRect::MakeEmpty(), fWas = SkRect::MakeEmpty();
  SkPoint fFrom{0, 0};
  int fDrag = 0, fFrames = 0, fPhase = 0;
  double fWalkUntil = -1;
};
}  // namespace

void pickScreenshot(Window& w, std::function<void(SkBitmap)> done) {
  View* v = w.openLayer(std::make_unique<Picker>(w.size(), std::move(done)), {0, 0}, true, false);
  w.focus(v);
  v->animate();
}

std::string jpegOf(const SkBitmap& b) {
  if (b.empty()) return {};
  const float k = std::min(1.f, (float)kWidest / std::max(b.width(), b.height()));
  const int w = std::max(1, (int)std::lround(b.width() * k)), h = std::max(1, (int)std::lround(b.height() * k));
  const sk_sp<SkSurface> s = SkSurfaces::Raster(SkImageInfo::Make(w, h, kN32_SkColorType, kOpaque_SkAlphaType, SkColorSpace::MakeSRGB()));
  if (!s) return {};
  s->getCanvas()->clear(SK_ColorBLACK);
  s->getCanvas()->drawImageRect(SkImages::RasterFromBitmap(b), SkRect::MakeIWH(w, h), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
  SkPixmap pm;
  if (!s->peekPixels(&pm)) return {};
  for (const int quality : {88, 78, 66, 52, 38}) {
    SkDynamicMemoryWStream out;
    SkJpegEncoder::Options o;
    o.fQuality = quality;
    if (!SkJpegEncoder::Encode(&out, pm, o)) return {};
    const sk_sp<SkData> d = out.detachAsData();
    if (d->size() <= kBiggest) return std::string((const char*)d->data(), d->size());
  }
  return {};
}

}  // namespace fn::feedback
