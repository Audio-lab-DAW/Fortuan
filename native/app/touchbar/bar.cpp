#include "touchbar/bar.h"

#include <algorithm>
#include <cmath>

#include "arrange/draw_util.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"

namespace fn::tbar {
using ui::fillP;
namespace {
constexpr SkColor kFace = 0xff2a2c31, kFaceDown = 0xff62666f, kSign = 0xffe9ebef, kQuiet = 0xff8b9099;  // colour: the strip is black glass in every theme
constexpr float kRound = 3;
constexpr double kOften = 1 / 60.0;       // pictures a second at most: the strip shows no more
constexpr double kPanelStays = 6;         // seconds without a finger, then the page has its place back
constexpr double kFirst = 0.4, kNext = 0.11;  // a brightness button that is held repeats

void sun(SkCanvas* c, float x, float y, float r) {
  c->drawCircle(x, y, r * 0.5f, fillP(kSign));
  SkPaint p = ui::lineP(kSign, 1.4f);
  p.setAntiAlias(true);
  for (int i = 0; i < 8; ++i) {
    const float a = (float)i * 0.7853982f, dx = std::cos(a), dy = std::sin(a);
    c->drawLine(x + dx * r * 0.78f, y + dy * r * 0.78f, x + dx * r * 1.15f, y + dy * r * 1.15f, p);
  }
}
void keyLight(SkCanvas* c, float x, float y, float r) {  // a key with its light over it
  SkPaint p = ui::lineP(kSign, 1.4f);
  p.setAntiAlias(true);
  c->drawRect(SkRect::MakeXYWH(x - r, y + r * 0.35f, r * 2, r * 0.55f), fillP(kSign));
  for (int i = -1; i <= 1; ++i) c->drawLine((float)i * r * 0.5f + x, y, (float)i * r * 0.95f + x, y - r * 0.8f, p);
}
void speaker(SkCanvas* c, float x, float y, int waves) {
  SkPathBuilder b;
  b.moveTo(x - 7, y - 2.5f).lineTo(x - 4, y - 2.5f).lineTo(x, y - 6).lineTo(x, y + 6).lineTo(x - 4, y + 2.5f).lineTo(x - 7, y + 2.5f).close();
  c->drawPath(b.detach(), fillP(kSign));
  SkPaint p = ui::lineP(kSign, 1.4f);
  p.setAntiAlias(true);
  for (int i = 0; i < waves; ++i) { const float r = 3.5f + 3.2f * (float)i; c->drawArc(SkRect::MakeLTRB(x + 1 - r, y - r, x + 1 + r, y + r), -45, 90, false, p); }
}
void sign(SkCanvas* c, float x, float y, bool plus) {
  c->drawRect(SkRect::MakeXYWH(x - 4, y - 0.75f, 8, 1.5f), fillP(kSign));
  if (plus) c->drawRect(SkRect::MakeXYWH(x - 0.75f, y - 4, 1.5f, 8), fillP(kSign));
}
SkRect slot(const SkRect& r) { return SkRect::MakeLTRB(r.left() + 34, r.centerY() - 3, r.right() - 12, r.centerY() + 3); }  // the volume's line
}  // namespace

void face(SkCanvas* c, const SkRect& r, bool down) { c->drawRRect(SkRRect::MakeRectXY(r, kRound, kRound), fillP(down ? kFaceDown : kFace)); }
void word(SkCanvas* c, const ui::Ctx& x, const std::string& s, float px, float height, float size, SkColor col) {
  ui::textAt(c, x, s, px - ui::textW(x, s, size) / 2, height / 2 + size * 0.36f, size, col);
}

class Bar::Wake : public ui::View {
 public:
  Bar* b = nullptr;
  void wake(double) override { if (b) { b->fWakeAt = 0; b->frame(); } }
};

Bar::Bar(ui::Window& w, App a, std::unique_ptr<Strip> s, std::function<void()> wake)
    : fWin(w), fApp(std::move(a)), fStrip(std::move(s)), fPage(songPage(fApp)), fWake(std::make_unique<Wake>()) {
  fWake->b = this;
  fStrip->tell = std::move(wake);
  fStrip->start();
}
Bar::~Bar() {
  fStrip.reset();  // its thread is gone before what it calls
  fWin.forget(fWake.get());
}

double Bar::now() const { return fWin.now(); }
void Bar::later(double t) {
  if (fWakeAt && fWakeAt <= t) return;
  fWin.wakeAt(fWake.get(), fWakeAt = t);
}

SkRect Bar::room() const { return SkRect::MakeLTRB(kEscW + kGap, 0, fWide - kMoreW - kGap - (fPanel ? kPanelW + kGap : 0), kHigh); }

std::vector<Bar::Button> Bar::buttons() const {
  std::vector<Button> v{{Esc, SkRect::MakeWH(kEscW, kHigh)}};
  if (fFn) {
    const float x0 = kEscW + kGap, w = (fWide - x0 - 11 * kGap) / 12;
    for (int i = 0; i < 12; ++i) v.push_back({F1 + i, SkRect::MakeXYWH(x0 + (float)i * (w + kGap), 0, w, kHigh)});
    return v;
  }
  v.push_back({fPanel ? Shut : More, SkRect::MakeXYWH(fWide - kMoreW, 0, kMoreW, kHigh)});
  if (fPanel) {
    float x = fWide - kMoreW - kGap - kPanelW;
    const bool s = fStrip->has(Light::Screen), k = fStrip->has(Light::Keys);
    constexpr float w = 44;
    for (int b : {Dim, Bright, KeysDim, KeysBright}) {
      if (!(b <= Bright ? s : k)) continue;
      v.push_back({b, SkRect::MakeXYWH(x, 0, w, kHigh)});
      x += w + kGap;
    }
    v.push_back({Volume, SkRect::MakeLTRB(x, 0, fWide - kMoreW - kGap, kHigh)});
  }
  return v;
}

// ============================================================================================ what is drawn
void Bar::button(SkCanvas* c, const ui::Ctx& x, const Button& b) {
  const bool down = std::any_of(fOn.begin(), fOn.end(), [&](auto& t) { return t.second.what == b.what; });
  const float mx = b.r.centerX(), my = b.r.centerY();
  face(c, b.r, down && b.what != Volume);
  switch (b.what) {
    case Esc: word(c, x, "esc", mx, kHigh, 13, kSign); break;
    case More: speaker(c, mx - 4, my, 2); break;
    case Shut: {
      SkPaint p = ui::lineP(kSign, 1.6f);
      p.setAntiAlias(true);
      c->drawLine(mx - 4.5f, my - 4.5f, mx + 4.5f, my + 4.5f, p);
      c->drawLine(mx + 4.5f, my - 4.5f, mx - 4.5f, my + 4.5f, p);
      break;
    }
    case Dim: case Bright: sun(c, mx - 8, my, b.what == Dim ? 5.f : 7.f); sign(c, mx + 10, my, b.what == Bright); break;
    case KeysDim: case KeysBright: keyLight(c, mx - 8, my, 7); sign(c, mx + 10, my, b.what == KeysBright); break;
    case Volume: {
      speaker(c, b.r.left() + 17, my, fVol <= 0 ? 0 : fVol < 0.5 ? 1 : 2);
      const SkRect s = slot(b.r);
      const float at = s.left() + s.width() * (float)std::clamp(fVol, 0.0, 1.0);
      c->drawRect(s, fillP(0xff121317));  // colour: the slider's empty part on black glass
      c->drawRect(SkRect::MakeLTRB(s.left(), s.top(), at, s.bottom()), fillP(kQuiet));
      c->drawRect(SkRect::MakeXYWH(at - 2, 5, 4, kHigh - 10), fillP(kSign));
      break;
    }
    default: if (b.what >= F1) word(c, x, "F" + std::to_string(b.what - F1 + 1), mx, kHigh, 13, kSign);
  }
}

void Bar::draw(const SkRect& what) {
  SkIRect px = SkRect::MakeXYWH(what.x() * fScale, what.y() * fScale, what.width() * fScale, what.height() * fScale).roundOut();
  if (!px.intersect(SkIRect::MakeWH(fSurf->width(), fSurf->height()))) return;
  SkCanvas* c = fSurf->getCanvas();
  c->save();
  c->clipIRect(px);
  c->clear(SK_ColorBLACK);
  if (!fDark) {
    c->scale(fScale, fScale);
    const ui::Ctx x{fWin.theme(), fWin.text(), fWin.now()};
    const SkRect area = SkRect::Make(px).makeOutset(1, 1);
    if (!fFn) {
      c->save();
      c->clipRect(room());
      fPage->paint(c, x, room(), fScale);
      c->restore();
    }
    for (const Button& b : buttons())
      if (SkRect::Intersects(SkRect::MakeXYWH(b.r.x() * fScale, 0, b.r.width() * fScale, b.r.height() * fScale), area)) button(c, x, b);
  }
  c->restore();
  SkPixmap pm;
  if (fSurf->peekPixels(&pm)) fStrip->show(pm, px);
}

void Bar::frame() {
  const SkISize size = fStrip->size();
  if (size.isEmpty()) { fSurf.reset(); forget(); return; }
  const double t = now();
  if (const int n = fStrip->connection(); !fSurf || n != fCount || fSurf->imageInfo().dimensions() != size) {
    fCount = n;
    fSurf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(size, SkColorSpace::MakeSRGB()));
    if (!fSurf) return;
    fScale = (float)size.height() / kHigh;
    fWide = (float)size.width() / fScale;
    fFn = false;
    fAll = true;
    fDrawn = -1;  // the glass is empty: this one doesn't wait
  }
  if (fHeld) hold(t);
  if (fPanel && fOn.empty() && t >= fPanelT + kPanelStays) fPanel = false, fAll = true;
  if (fPanel && fApp.volume && std::fabs(fApp.volume() - fVol) > 0.002) fVol = fApp.volume(), fAgain = true;
  if (fPanel) later(fPanelT + kPanelStays);
  if (t >= fDrawn && t - fDrawn < kOften - 1e-3) { later(fDrawn + kOften); return; }
  SkRect what = SkRect::MakeEmpty();
  if (!fDark && !fFn) {
    what = fPage->changed(room(), fScale, t, fAll);
    if (const double d = fPage->due()) later(std::max(d, t + kOften));
  }
  if (fAgain) for (const Button& b : buttons()) what.join(b.r.makeOutset(1, 0));  // a button went down or up, or the volume moved: all of them are cheap
  if (fAll) what = SkRect::MakeWH(fWide, kHigh);
  if (what.isEmpty()) return;
  fAll = fAgain = false;
  fDrawn = t;
  draw(what);
}

// ============================================================================================ what is touched
void Bar::pump() {
  for (Input in; fStrip->take(in);) put(in);
  if (const bool d = fStrip->dark(); d != fToldDark) {  // only when it changes: a touch lights the strip before the screen is back
    fDark = fToldDark = d;
    fAll = true;
    forget();
  }
  frame();
}

void Bar::forget() {
  for (auto& [id, t] : fOn) if (t.what == ThePage) fPage->lost();
  fOn.clear();
  fHeld = None;
}

void Bar::put(const Input& in) {
  if (!fSurf) return;
  const double t = now();
  if (in.fn != fFn) {
    fFn = in.fn;
    forget();
    fAll = true;
    fSwallow = !in.down.empty();  // these fingers came down on what is not there any more
  }
  if (!in.down.empty() && fApp.used && t - fUsed > 1) fUsed = t, fApp.used();
  if (fDark && !in.down.empty()) {  // the first touch only brings the picture back
    fDark = false;
    fAll = fSwallow = true;
  }
  if (in.down.empty()) fSwallow = false;
  if (fSwallow) return;
  for (auto it = fOn.begin(); it != fOn.end();) {  // the ones that were lifted
    const bool there = std::any_of(in.down.begin(), in.down.end(), [&](const Finger& f) { return f.id == it->first; });
    if (there) { ++it; continue; }
    const int what = it->second.what;
    it = fOn.erase(it);
    if (what == ThePage) fPage->up();
    if (what == fHeld) fHeld = None;
    if (what != ThePage) fAgain = true;
  }
  for (const Finger& f : in.down) {
    const float px = f.x / fScale;
    if (auto it = fOn.find(f.id); it != fOn.end()) {
      if (it->second.x == px) continue;
      it->second.x = px;
      if (it->second.what == ThePage) fPage->move(px);
      if (it->second.what == Volume) press(Volume, px);
      continue;
    }
    int what = None;
    for (const Button& b : buttons()) if (px >= b.r.left() - kGap / 2 && px < b.r.right() + kGap / 2) what = b.what;
    if (!what && !fFn && px >= room().left() && px < room().right()) what = ThePage;
    if (what == ThePage && std::any_of(fOn.begin(), fOn.end(), [](auto& o) { return o.second.what == ThePage; })) what = None;  // a second finger does nothing
    fOn[f.id] = {what, px};
    if (what == ThePage) fPage->down(px);
    else if (what) press(what, px);
  }
  if (fPanel) fPanelT = t;
}

void Bar::press(int what, float px) {
  fAgain = true;
  switch (what) {
    case Esc: fStrip->key(kEsc); break;
    case More: case Shut:
      if (std::any_of(fOn.begin(), fOn.end(), [](auto& t) { return t.second.what == ThePage; })) break;  // the page is in the hand
      fPanel = what == More;
      fAll = true;
      fPanelT = now();
      if (fPanel && fApp.volume) fVol = fApp.volume();
      break;
    case Dim: case Bright: case KeysDim: case KeysBright:
      fStrip->light(what <= Bright ? Light::Screen : Light::Keys, what == Bright || what == KeysBright);
      fHeld = what;
      fRepeat = now() + kFirst;
      later(fRepeat);
      break;
    case Volume:
      for (const Button& b : buttons()) if (b.what == Volume && fApp.setVolume) {
        const SkRect s = slot(b.r);
        fApp.setVolume(fVol = std::clamp((px - s.left()) / s.width(), 0.f, 1.f));
      }
      break;
    default: if (what >= F1 && what < F1 + 12) fStrip->key(kF[what - F1]);
  }
}

void Bar::hold(double t) {
  if (t >= fRepeat - 1e-6) {
    fStrip->light(fHeld <= Bright ? Light::Screen : Light::Keys, fHeld == Bright || fHeld == KeysBright);
    fRepeat = t + kNext;
  }
  later(fRepeat);
}

}  // namespace fn::tbar
