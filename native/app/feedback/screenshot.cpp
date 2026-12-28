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
#include "include/encode/SkJpegEncoder.h"
#include "yoga/Yoga.h"

namespace fn::feedback {
namespace {
using namespace fn::ui;

constexpr int kWidest = 1600;           // pixels
constexpr size_t kBiggest = 480 * 1000;  // bytes; the server takes 700,000
constexpr float kBox = 6;               // points: less is a click

class Picker : public View {
 public:
  Picker(SkSize size, std::function<void(SkBitmap)> done) : fSize(size), fDone(std::move(done)) {
    movable = false;
    wholeWindow = true;
    dimsUnder = false;
    cursor = Cursor::Cross;
    width(size.width()).height(size.height());
    alignItems(1);
    fHint = add<Box>(Box::Panel2, 10.f, true);
    fHint->padding(6, 12);
    YGNodeStyleSetMargin(fHint->node(), YGEdgeTop, 60);
    fHint->add<Label>("Draw a box · Click: whole window · Esc: cancel", 2, Label::Ink)->oneLine();
    fHint->setHidden(true);
  }
  bool tick(double) override {
    if (++fFrames < 3) { invalidate(SkRect::MakeWH(1, 1)); return true; }  // what was closed for it is gone from the picture then
    fShot = window()->photo();
    if (fShot.empty()) { finish({}); return false; }
    fShot.setImmutable();
    fImage = SkImages::RasterFromBitmap(fShot);
    fHint->setHidden(false);
    invalidate();
    return false;
  }
  void paint(SkCanvas* c, const Ctx&) override {
    if (!fImage) return;
    const SkRect all = bounds();
    c->drawImageRect(fImage, all, SkSamplingOptions(SkFilterMode::kLinear));
    const SkRect r = box();
    SkPaint dim;
    dim.setColor(0x80000000);
    c->save();
    if (!r.isEmpty()) c->clipRect(r, SkClipOp::kDifference);
    c->drawRect(all, dim);
    c->restore();
    if (r.isEmpty()) return;
    SkPaint edge;
    edge.setStyle(SkPaint::kStroke_Style);
    edge.setStrokeWidth(1);
    edge.setColor(SK_ColorWHITE);
    c->drawRect(r.makeOutset(0.5f, 0.5f), edge);
  }
  bool pointer(const PointerEvent& e, SkPoint p) override {
    if (!fImage) return true;
    p = {std::clamp(p.x(), 0.f, bounds().width()), std::clamp(p.y(), 0.f, bounds().height())};
    if (e.kind == PointerEvent::Down) {
      if (e.button != 0) { finish({}); return true; }
      fFrom = fTo = p;
      fDown = true;
    } else if (e.kind == PointerEvent::Move && fDown) {
      fTo = p;
      fHint->setHidden(!box().isEmpty());
      invalidate();
    } else if (e.kind == PointerEvent::Up && fDown) {
      fTo = p;
      fDown = false;
      const SkRect r = box();
      finish(r.isEmpty() ? fShot : cut(r));
    }
    return true;
  }
  bool scroll(const ScrollEvent&, SkPoint) override { return true; }
  bool canFocus() const override { return true; }
  bool key(const KeyEvent& e) override {
    if (e.down && e.key == Key::Escape) finish({});
    return true;  // nothing in the song is changed by a key now
  }
  bool text(const TextEvent&) override { return true; }
  std::string describe() const override { return "Screenshot"; }

 private:
  SkRect box() const {
    SkRect r = SkRect::MakeLTRB(fFrom.x(), fFrom.y(), fTo.x(), fTo.y());
    r.sort();
    return r.width() < kBox || r.height() < kBox ? SkRect::MakeEmpty() : r;
  }
  SkBitmap cut(const SkRect& r) const {
    const float kx = fShot.width() / bounds().width(), ky = fShot.height() / bounds().height();
    SkIRect px = SkRect::MakeLTRB(r.left() * kx, r.top() * ky, r.right() * kx, r.bottom() * ky).roundOut();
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
  SkSize fSize;
  std::function<void(SkBitmap)> fDone;
  Box* fHint = nullptr;
  SkBitmap fShot;
  sk_sp<SkImage> fImage;
  SkPoint fFrom{0, 0}, fTo{0, 0};
  bool fDown = false;
  int fFrames = 0;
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
