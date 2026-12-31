// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see picture.h.
#include "video/picture.h"

#include "frame/frame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "core/app_core.h"
#include "core/ui/win_tab.h"
#include "frame/frame.h"
#include "include/core/SkImage.h"
#include "video/icons.h"
#include "yoga/Yoga.h"

namespace fn::video {
using namespace ui;
namespace {
constexpr double kAhead = 2;  // seconds the ring needs to fill
bool pref(Scorer& s, const char* k) { return s.app().frame().prefs.text(k) != "off"; }
void setPref(Scorer& s, const char* k, bool on) { s.app().frame().prefs.set(k, frame::Json(std::string(on ? "on" : "off"))); }
}  // namespace

Picture::Picture(Scorer& s) : Box(Panel2, 8, true), fS(s) {
  clips = true;
  winId = "film";
  View* top = add<View>();
  top->row().alignItems(1).padding(6, 8).height(30).shrink(0);
  WinTab* tab = addWinTab(this, top, "Film", [this] { fS.showPicture(false); }, [this] { return own(); })->canFill();
  for (int i = 0; i < song::Song::kTakes; ++i) {
    TabTool t;
    t.name = std::string(1, (char)('A' + i));
    t.run = [this, i] { fS.useTake(i); };
    t.lit = [this, i] { return fS.take() == i; };
    t.tip = "Take " + t.name + ": Other music and tempo for same film. A new one begins as a copy";
    Button* b = tab->addTool(t);
    b->onRightClick = [this, b, i] {
      ui::MenuItem m;
      m.label = "Empty Take";
      const song::Song* S = fS.app().arrangement()->song();
      m.disabled = !S || i == S->take() || !S->takeUsed(i);
      m.run = [this, i] { if (song::Song* S = fS.app().arrangement()->song(); S && S->dropTake(i)) fS.app().arrangement()->edited(false); };
      ui::openMenu(*window(), {m}, {b->winRect().left(), b->winRect().bottom()});
    };
    b->menuMark = false;
    fTakes[i] = b;
  }
  fScreen = add<Screen>(s);
  fScreen->rings = pref(s, "video.streamer");
  fScreen->flash = pref(s, "video.punch");
  fScreen->words = pref(s, "video.words");
  size((float)std::atof(s.app().frame().prefs.text("video.width").c_str()));
}
Picture::~Picture() { fS.pictureGone(); }

Picture* Picture::open(Scorer& s) {
  auto v = std::make_unique<Picture>(s);
  Picture* p = v.get();
  Window& w = s.app().ui();
  p->stays = true;
  // low at the right, where the tools of the steps and the strip leave it alone
  const float pw = YGNodeStyleGetWidth(p->node()).value, ph = YGNodeStyleGetHeight(p->node()).value;
  w.openLayer(std::move(v), {std::max(8.f, w.size().width() - pw - 24), std::max(190.f, w.size().height() - ph - 172)}, false, false);
  return p;
}

void Picture::size(float w) {
  if (!(w > 0)) w = 340;
  w = std::clamp(w, 200.f, 1600.f);
  const Score& sc = fS.sc;
  const float shape = sc.w > 0 && sc.h > 0 ? (float)sc.h / (float)sc.w : 9 / 16.f;
  float h = w * shape;
  if (h > 900) { w *= 900 / h; h = 900; }
  width(std::round(w)).height(std::round(h) + 30);
  if (window()) { relayout(); playhead(); }
}

std::vector<ui::MenuItem> Picture::own() {
  std::vector<ui::MenuItem> v;
  auto tick = [&](const char* label, const char* key, bool Screen::* what) {
    ui::MenuItem m;
    m.label = label;
    m.check = true;
    m.checked = fScreen->*what;
    m.run = [this, key, what] { fScreen->*what = !(fScreen->*what); setPref(fS, key, fScreen->*what); fScreen->invalidate(); };
    v.push_back(std::move(m));
  };
  tick("Ring before Moments", "video.streamer", &Screen::rings);
  tick("Flash on Musts", "video.punch", &Screen::flash);
  tick("Next Moment in Words", "video.words", &Screen::words);
  v.push_back({"-", nullptr});
  for (const auto& [name, w] : {std::pair<const char*, float>{"Small", 340}, {"Medium", 520}, {"Large", 800}}) {
    ui::MenuItem m;
    m.label = name;
    m.run = [this, w = w] { size(w); fS.app().frame().prefs.set("video.width", frame::Json(std::to_string((int)w))); };
    v.push_back(std::move(m));
  }
  return v;
}
void Picture::playhead() { fScreen->playhead(); }
void Picture::frameCame() { playhead(); }
void Picture::refresh() { invalidate(); fScreen->invalidate(); fScreen->playhead(); }

// ============================================================================================ the picture

SkRect Screen::room() const {
  const SkRect b = bounds();
  const Score& sc = fS.sc;
  const float r = sc.w > 0 && sc.h > 0 ? (float)sc.w / (float)sc.h : 16 / 9.f;
  const float w = std::min(b.width(), b.height() * r), h = w / r;
  return SkRect::MakeXYWH(std::round((b.width() - w) / 2), std::round((b.height() - h) / 2), std::round(w), std::round(h));
}

const Moment* Screen::coming(double* in) const {
  const double t = fS.now();
  for (const Moment& m : fS.sc.moments)
    if (m.s >= t - 1e-4) { if (in) *in = m.s - t; return &m; }
  return nullptr;
}
float Screen::ring(const Moment** of) const {
  if (!rings || fS.now() < 0) return -1;
  for (const Moment& m : fS.sc.moments) {  // a cut is seen by itself: only one that must land has a ring
    if (m.kind == Kind::Cut && !m.must) continue;
    const double in = m.s - fS.now();
    if (in >= 0 && in < kAhead) { if (of) *of = &m; return float(1 - in / kAhead); }
  }
  return -1;
}
bool Screen::punch() const {
  if (!flash) return false;
  const double t = fS.now(), two = 2 / std::max(1.0, fS.sc.fps) + 0.02;
  return std::any_of(fS.sc.moments.begin(), fS.sc.moments.end(), [&](const Moment& m) { return m.must && t >= m.s - 1e-4 && t < m.s + two; });
}

void Screen::playhead() {
  if (hidden() || !window()) return;
  Film* f = fS.film();
  const SkRect r = room();
  if (f && f->ready() && !r.isEmpty()) {
    const float px = pixelScale();
    const double t = std::clamp(fS.now(), 0.0, std::max(0.0, fS.sc.dur - 0.5 / fS.sc.fps));
    f->want(t, fS.playing(), (int)std::ceil(r.width() * px), (int)std::ceil(r.height() * px));
    if (!f->shown(t)) invalidate(r);
  }
  std::string w;
  if (words) {
    double in = 0;
    if (const Moment* m = coming(&in)) {
      const double beats = fS.app().arrangement()->song() ? fS.beatOf(m->s) - fS.beatOf(fS.now()) : 0;
      char t[64];
      std::snprintf(t, sizeof t, "%.1f s   %d %s", in, (int)std::ceil(beats - 1e-3), (int)std::ceil(beats - 1e-3) == 1 ? "beat" : "beats");
      w = t;
    }
  }
  if (w != fWords) { fWords = w; invalidate(SkRect::MakeXYWH(r.left(), r.bottom() - 30, r.width(), 30)); }
  overlayMoved();
}

void Screen::paint(SkCanvas* c, const Ctx& x) {
  useOverlay();
  c->drawRect(bounds(), fillP(SK_ColorBLACK));
  if (!fS.sc.on) return;
  const SkRect r = room();
  Film* f = fS.film();
  const double t = std::clamp(fS.now(), 0.0, std::max(0.0, fS.sc.dur - 0.5 / fS.sc.fps));
  const sk_sp<SkImage> i = f && f->ready() ? f->now(t) : nullptr;
  if (i) c->drawImageRect(i, r, SkSamplingOptions(SkFilterMode::kLinear));
  else {
    const std::string s = fS.missing() ? "Film not found" : "Opening film…";
    textAt(c, x, s, r.centerX() - textW(x, s, 13) / 2, r.centerY(), 13, SkColorSetRGB(190, 192, 200));  // colour: on the black of the picture
  }
  if (fS.now() < -1e-3 || fS.now() > fS.sc.dur + 1e-3) c->drawRect(r, fillP(withAlpha(SK_ColorBLACK, 0.6f)));  // the song is before or after the film
  if (double in = 0; words) {
    if (const Moment* m = coming(&in); m && !fWords.empty() && r.width() > 180) {
      const std::string n = m->name.empty() ? kindName(m->kind) : m->name;
      const float w = std::min(r.width() - 12, 26 + textW(x, n, 11) + 10 + textW(x, fWords, 11) + 10);
      const SkRect b = SkRect::MakeXYWH(r.left() + 6, r.bottom() - 25, w, 19);
      c->drawRoundRect(b, 4, 4, fillP(withAlpha(SK_ColorBLACK, 0.62f)));
      c->save();
      c->clipRect(b);
      drawIcon(c, m->kind, SkRect::MakeXYWH(b.left() + 5, b.top() + 2.5f, 14, 14), kindCol(x.th.screen ? *x.th.screen : x.th, m->kind));
      textAt(c, x, n, b.left() + 24, b.top() + 13.5f, 11, SK_ColorWHITE);
      textAt(c, x, fWords, b.left() + 34 + textW(x, n, 11), b.top() + 13.5f, 11, SkColorSetRGB(205, 207, 214));  // colour: on the dark plate over the film
      c->restore();
    }
  }
}

void Screen::paintOverlay(SkCanvas* c, const Ctx& x) {
  if (!fS.sc.on) return;
  const SkRect r = room();
  const Moment* m = nullptr;
  if (const float at = ring(&m); at >= 0 && m && r.width() > 120) {
    const float d = std::clamp(r.width() / 9, 44.f, 72.f), k = d / 44;
    const SkPoint o{r.right() - 10 * k - d / 2, r.top() + 10 * k + d / 2};
    const SkRect e = SkRect::MakeLTRB(o.x() - 19 * k, o.y() - 19 * k, o.x() + 19 * k, o.y() + 19 * k);
    const SkColor col = kindCol(x.th.screen ? *x.th.screen : x.th, m->kind);
    c->drawCircle(o, d / 2, fillP(withAlpha(SK_ColorBLACK, 0.6f)));
    SkPaint p = lineP(withAlpha(SK_ColorWHITE, 0.2f), 2.5f * k);
    p.setAntiAlias(true);
    c->drawCircle(o, 19 * k, p);
    p.setColor(col);
    p.setStrokeWidth((m->must ? 4.f : 2.5f) * k);
    c->drawArc(e, -90, 360 * std::round(at * 120) / 120, false, p);
    drawIcon(c, m->kind, SkRect::MakeXYWH(o.x() - 9 * k, o.y() - 9 * k, 18 * k, 18 * k), col);
  }
  if (punch()) c->drawCircle(r.centerX(), r.centerY(), r.height() / 12, fillP(withAlpha(SK_ColorWHITE, 0.92f)));
}

Cursor Screen::cursorAt(SkPoint p, uint32_t) const { return p.x() > bounds().width() - 16 && p.y() > bounds().height() - 16 ? Cursor::SizeH : Cursor::None; }
std::string Screen::hintAt(SkPoint p) const {
  if (p.x() > bounds().width() - 16 && p.y() > bounds().height() - 16) return "Drag to make picture larger or smaller";
  return "Drag sideways to wind film · Double-click to mark a moment here";
}

bool Screen::pointer(const PointerEvent& e, SkPoint p) {
  if (!fS.sc.on) return false;
  if (e.kind == PointerEvent::Down) {
    if (e.button) return false;
    if (fS.missing()) { fS.choose(); return true; }
    fSizing = p.x() > bounds().width() - 16 && p.y() > bounds().height() - 16;
    if (!fSizing && e.clicks >= 2) { fS.tap(); return true; }
    fX0 = p.x();
    fW0 = fSizing ? bounds().width() : (float)fS.now();
    fMoving = false;
    return true;
  }
  if (e.kind == PointerEvent::Move && window() && window()->captured() == this) {
    if (!fMoving && std::fabs(p.x() - fX0) < 3) return true;
    fMoving = true;
    if (fSizing) static_cast<Picture*>(parent())->size(fW0 + p.x() - fX0);
    else fS.go(std::clamp((double)fW0 + (p.x() - fX0) / bounds().width() * std::min(20.0, fS.sc.dur), 0.0, fS.sc.dur));
    return true;
  }
  if (e.kind == PointerEvent::Up) {
    if (fSizing && fMoving) fS.app().frame().prefs.set("video.width", frame::Json(std::to_string((int)bounds().width())));
    fSizing = fMoving = false;
    return true;
  }
  return false;
}

}  // namespace fn::video
