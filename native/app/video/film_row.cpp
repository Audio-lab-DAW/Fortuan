// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see film_row.h.
#include "video/film_row.h"

#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "arrange/draw_util.h"
#include "core/app_core.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkImage.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "video/icons.h"
#include "yoga/Yoga.h"

namespace fn::video {
using namespace ui;

namespace {
std::string moment(const Moment& m) { return m.name.empty() ? kindName(m.kind) : m.name; }
SkColor beatInk(const Theme& t, double off) { const double a = std::fabs(off); return a <= kLands ? t.ok : a <= kClose ? t.warn : t.over; }
}  // namespace

float FilmRow::xOf(double s) const { return float((scorer->beatOf(s) - fS->view().x0) * fS->view().ppb); }
double FilmRow::secAt(float px) const { return scorer->secOf(std::max(0.0, fS->view().x0 + px / fS->view().ppb)); }

void FilmRow::sync() {
  const bool rows = scorer && scorer->sc.on && scorer->tools && scorer->step == Step::Sounds;
  const bool line = scorer && !rows && !scorer->sc.needs.empty();
  const float h = kH + (rows ? kRow * kSounds : line ? 8 : 0);
  if (rows == fRows && h == YGNodeStyleGetHeight(node()).value) return;
  fRows = rows;
  height(h);
  if (fS->filmHead) fS->filmHead->height(h);
  relayout();
}

SkRect FilmRow::flagAt(int i) const {
  const Moment& m = scorer->sc.moments[(size_t)i];
  return SkRect::MakeXYWH(std::round(xOf(m.s) - kFlag / 2), 0, kFlag, kFlag);
}
SkRect FilmRow::needAt(int i) const {
  const Need& n = scorer->sc.needs[(size_t)i];
  const float a = xOf(n.a);
  return SkRect::MakeLTRB(a, kH + kRow * (float)(int)n.kind + 2, std::max(a + 6, xOf(n.b)), kH + kRow * (float)((int)n.kind + 1) - 2);
}
SkPoint FilmRow::moodAt(int i) const {
  const Mood& m = scorer->sc.mood[(size_t)i];
  return {xOf(m.s), float(kH - 5 - m.v * (kH - 10))};
}
int FilmRow::flagUnder(SkPoint p) const {
  if (p.y() > kFlag + 4 || scorer->drawMood) return -1;
  int best = -1;
  float d = kFlag / 2 + 2;
  for (int i = 0; i < (int)scorer->sc.moments.size(); ++i)
    if (const float q = std::fabs(flagAt(i).centerX() - p.x()); q < d || (q == d && scorer->sc.moments[(size_t)i].id == scorer->picked)) { d = q; best = i; }
  return best;
}
int FilmRow::needUnder(SkPoint p, int* edge) const {
  if (!fRows || p.y() < kH) return -1;
  for (int i = (int)scorer->sc.needs.size() - 1; i >= 0; --i) {
    const SkRect r = needAt(i).makeOutset(2, 2);
    if (!r.contains(p.x(), p.y())) continue;
    if (edge) *edge = r.width() < 22 ? 0 : p.x() < r.left() + 7 ? -1 : p.x() > r.right() - 7 ? 1 : 0;
    return i;
  }
  return -1;
}
int FilmRow::moodUnder(SkPoint p) const {
  for (int i = 0; i < (int)scorer->sc.mood.size(); ++i) if (const SkPoint d = moodAt(i); std::hypot(d.x() - p.x(), d.y() - p.y()) < 9) return i;
  return -1;
}
double FilmRow::snapped(double s, bool free) const {
  const Score& sc = scorer->sc;
  s = std::clamp(s, 0.0, sc.dur);
  if (free) return s;
  double best = sc.frame(s), d = 5;
  for (double c : sc.cuts) if (const double q = std::fabs(xOf(c) - xOf(s)); q < d) { d = q; best = c; }
  return best;
}

// the colour a shot goes on in behind its frame
SkColor FilmRow::meanOf(double s, const sk_sp<SkImage>& i) {
  if (const auto it = fMean.find(s); it != fMean.end()) return it->second;
  if (!i) return 0;
  SkBitmap b;
  b.allocN32Pixels(4, 4);
  if (!i->scalePixels(b.pixmap(), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear))) return 0;
  int r = 0, g = 0, l = 0;
  for (int k = 0; k < 16; ++k) { const SkColor c = b.getColor(k % 4, k / 4); r += SkColorGetR(c); g += SkColorGetG(c); l += SkColorGetB(c); }
  if (fMean.size() > 4000) fMean.clear();
  return fMean[s] = SkColorSetRGB(U8CPU(r / 16), U8CPU(g / 16), U8CPU(l / 16));
}

float FilmRow::frameH() const { return scorer && scorer->sc.sound && !scorer->missing() ? kH - kWave : kH; }

void FilmRow::paintStrip(SkCanvas* c, const Ctx& x) {
  Score& sc = scorer->sc;
  Film* film = scorer->film();
  const SkRect a = SkRect::MakeLTRB(area().left(), 0, area().right(), kH);
  const float fh = frameH(), px = window() ? pixelScale() : 1;
  const float wide = std::max(12.f, std::round((fh - 2) * (sc.w > 0 && sc.h > 0 ? std::clamp((float)sc.w / (float)sc.h, 0.4f, 3.f) : 16 / 9.f)));
  const bool ready = film && film->ready();
  c->save();
  c->clipRect(a);
  for (size_t k = 0; k <= sc.cuts.size(); ++k) {
    const double s0 = k ? sc.cuts[k - 1] : 0, s1 = k < sc.cuts.size() ? sc.cuts[k] : sc.dur, half = 0.5 / sc.fps;
    const float l = std::round(xOf(s0)), r = std::round(xOf(s1)) - 1;
    if (r < a.left() || l > a.right()) continue;
    const SkRect box = SkRect::MakeLTRB(l, 1, std::max(l + 1, r), fh - 1);
    // too narrow to know anything on it: its colour, if it is known, and no frame is asked for
    const int h = (int)std::ceil(fh * px);
    const sk_sp<SkImage> one = ready && box.width() >= 6 ? film->thumb(s0 + half, h) : nullptr;
    const SkColor m = meanOf(s0, one);
    c->drawRect(box, fillP(m ? mix(m, x.th.display, 0.6f) : x.th.display));
    if (!one) continue;
    // frame beside frame from the shot's first one on, each as the film is there. On a grid of quarter seconds, so that a zoom
    // finds most of them again; until one is made the first stands for it
    for (int n = std::max(0, (int)std::floor((a.left() - box.left()) / wide)); box.left() + wide * (float)n < std::min(box.right(), a.right()); ++n) {
      const float at = box.left() + wide * (float)n, w = std::min(wide, box.right() - at);
      sk_sp<SkImage> i = one;
      if (n) if (const double s = s0 + half + std::floor((secAt(at) - s0) * 4) / 4; s > s0 + half && s < s1 - half) if (auto q = film->thumb(s, h)) i = q;
      const float iw = (float)i->width(), ih = (float)i->height(), part = iw * w / wide;
      c->drawImageRect(i, n ? SkRect::MakeWH(part, ih) : SkRect::MakeXYWH((iw - part) / 2, 0, part, ih), SkRect::MakeXYWH(at, box.top(), w, box.height()),
                       SkSamplingOptions(SkFilterMode::kLinear), nullptr, SkCanvas::kStrict_SrcRectConstraint);
      if (n) c->drawRect(SkRect::MakeXYWH(at, box.top(), 1, box.height()), fillP(withAlpha(SK_ColorBLACK, 0.35f)));
    }
  }
  // its own sound, as loud as it is there
  if (const auto wave = ready && fh < kH ? film->wave() : nullptr; wave && !wave->empty()) {
    const float mid = std::round((fh + kH) / 2), half = kWave / 2 - 2;
    const float from = std::max(a.left(), xOf(0)), to = std::min(a.right(), xOf(sc.dur));
    SkPathBuilder up;
    std::vector<SkPoint> top;
    double t0 = secAt(from);
    for (float q = from; q < to; q += 1) {
      const double t1 = secAt(q + 1);
      int v = 0;
      const int i0 = std::max(0, (int)(t0 * Film::kWave)), i1 = std::min((int)wave->size() - 1, std::max(i0, (int)(t1 * Film::kWave)));
      for (int i = i0, by = std::max(1, (i1 - i0) / 64); i <= i1; i += by) v = std::max(v, (int)(*wave)[(size_t)i]);
      top.push_back({q, half * std::sqrt((float)v / 255)});  // quiet speech is to be seen beside a hit
      t0 = t1;
    }
    if (top.size() > 1) {
      up.moveTo(top[0].x(), mid - std::max(0.5f, top[0].y()));
      for (const SkPoint& p : top) up.lineTo(p.x(), mid - std::max(0.5f, p.y()));
      for (auto p = top.rbegin(); p != top.rend(); ++p) up.lineTo(p->x(), mid + std::max(0.5f, p->y()));
      up.close();
      c->drawPath(up.detach(), fillP(withAlpha(x.th.ink, 0.42f)));
    }
  }
  // the mood: how full the music wants to be
  if ((!sc.mood.empty() && !scorer->missing()) || scorer->drawMood) {
    if (scorer->drawMood) c->drawRect(a, fillP(withAlpha(SK_ColorBLACK, 0.35f)));
    if (!sc.mood.empty()) {
      SkPathBuilder l;
      const SkPoint f = moodAt(0), z = moodAt((int)sc.mood.size() - 1);
      l.moveTo(xOf(0), f.y());
      for (int i = 0; i < (int)sc.mood.size(); ++i) l.lineTo(moodAt(i));
      l.lineTo(xOf(sc.dur), z.y());
      const SkPath line = l.snapshot();
      l.lineTo(xOf(sc.dur), kH);
      l.lineTo(xOf(0), kH);
      l.close();
      c->drawPath(l.detach(), fillP(withAlpha(x.th.accent, 0.16f)));
      SkPaint p = lineP(x.th.accent, 1.6f);
      p.setAntiAlias(true);
      c->drawPath(line, p);
      if (scorer->drawMood) for (int i = 0; i < (int)sc.mood.size(); ++i) { const SkPoint d = moodAt(i); c->drawCircle(d, 4, fillP(SK_ColorWHITE)); c->drawCircle(d, 2.6f, fillP(x.th.accent)); }
    }
  }
  // the moments
  const float dim = scorer->drawMood ? 0.35f : 1;
  float room = a.left();  // where the next name may begin
  for (int i = 0; i < (int)sc.moments.size(); ++i) {
    const Moment& m = sc.moments[(size_t)i];
    const SkRect f = flagAt(i);
    const float at = std::round(xOf(m.s));
    const SkColor col = kindCol(x.th, m.kind);
    const bool on = m.id == scorer->picked;
    if (m.kind == Kind::Silence && m.len > 0) {
      const SkRect h = SkRect::MakeLTRB(at, kFlag, xOf(m.s + m.len), kH);
      if (h.right() > a.left() && h.left() < a.right()) {
        c->save();
        c->clipRect(h);
        c->drawRect(h, fillP(withAlpha(SK_ColorBLACK, 0.45f * dim)));
        for (float q = std::floor(std::max(h.left(), a.left()) / 8) * 8 - kH; q < std::min(h.right(), a.right()); q += 8) c->drawLine(q, kH, q + kH, 0, lineP(withAlpha(col, 0.5f * dim)));
        c->restore();
        c->drawRect(SkRect::MakeXYWH(h.right() - 2, h.top(), 2, h.height()), fillP(withAlpha(col, dim)));
      }
    }
    if (f.right() < a.left() || f.left() > a.right()) continue;
    c->drawRect(SkRect::MakeXYWH(at, kFlag, 1, kH - kFlag), fillP(withAlpha(col, (on ? 0.9f : 0.6f) * dim)));
    const float cr = markCorner(3);
    c->drawRoundRect(f.makeInset(0.5f, 0.5f), cr, cr, fillP(m.must ? withAlpha(col, dim) : withAlpha(x.th.panel, 0.94f * dim)));
    if (!m.must) { SkPaint p = lineP(withAlpha(col, dim), 1.25f); p.setAntiAlias(true); c->drawRoundRect(f.makeInset(1, 1), cr, cr, p); }
    if (on) { SkPaint p = lineP(withAlpha(x.th.ink, dim), 1.5f); p.setAntiAlias(true); c->drawRoundRect(f.makeInset(0.75f, 0.75f), cr, cr, p); }
    drawIcon(c, m.kind, SkRect::MakeXYWH(f.left() + 3, f.top() + 3, 14, 14), withAlpha(m.must ? inkOn(col) : col, dim));
    c->drawRect(SkRect::MakeXYWH(f.left() + 2, kFlag + 1, kFlag - 4, 3), fillP(withAlpha(beatInk(x.th, scorer->offBeat(m)), dim)));
    if (!m.name.empty() && !scorer->drawMood) {
      const float w = textW(x, m.name, 10), l = f.right() + 3, next = i + 1 < (int)sc.moments.size() ? flagAt(i + 1).left() : a.right();
      if (l > room && l + w + 3 < next) {
        c->drawRect(SkRect::MakeXYWH(l - 2, 2, w + 5, 14), fillP(withAlpha(x.th.panel, 0.82f)));
        textAt(c, x, m.name, l, 13, 10, x.th.ink);
        room = l + w;
      }
    }
  }
  c->restore();
}

void FilmRow::paintNeeds(SkCanvas* c, const Ctx& x) {
  const Score& sc = scorer->sc;
  const float L = area().left(), W = area().right();
  if (!fRows) {  // all of them on one thin line: what is there, what is still open
    for (const Need& n : sc.needs) {
      const float a = xOf(n.a), b = std::max(a + 2, xOf(n.b));
      if (b < L || a > W) continue;
      const SkColor col = soundCol(x.th, n.kind);
      c->drawRect(SkRect::MakeLTRB(a, kH + 2, b, kH + 6), fillP(withAlpha(col, n.done ? 0.85f : 0.3f)));
    }
    return;
  }
  for (int k = 0; k < kSounds; ++k) {
    const float y = kH + kRow * (float)k;
    c->drawRect(SkRect::MakeLTRB(L, y, W, y + kRow), fillP(k % 2 ? x.th.panel : x.th.panel2));
  }
  const float cr = markCorner(2);
  for (int i = 0; i < (int)sc.needs.size(); ++i) {
    const Need& n = sc.needs[(size_t)i];
    const SkRect r = needAt(i);
    if (r.right() < L || r.left() > W) continue;
    const SkColor col = soundCol(x.th, n.kind);
    if (n.done) c->drawRoundRect(r, cr, cr, fillP(withAlpha(col, 0.42f)));
    else {
      SkPaint p = lineP(col, 1);
      p.setAntiAlias(true);
      c->drawRoundRect(r, cr, cr, fillP(withAlpha(col, 0.08f)));
      c->drawRoundRect(r.makeInset(0.5f, 0.5f), cr, cr, p);
    }
    if (n.id == scorer->picked) { SkPaint p = lineP(x.th.ink, 1.5f); p.setAntiAlias(true); c->drawRoundRect(r.makeInset(0.5f, 0.5f), cr, cr, p); }
    c->save();
    c->clipRect(r);
    const float l = std::max(r.left(), L) + 4;
    if (n.done) drawIcon(c, Pic::Tick, SkRect::MakeXYWH(l, r.centerY() - 5, 10, 10), x.th.ink);
    textAt(c, x, n.name.empty() ? soundName(n.kind) : n.name, l + (n.done ? 13 : 0), r.centerY() + 3.4f, 9.5f, n.done ? x.th.ink : x.th.lab);
    c->restore();
  }
}

void FilmRow::paint(SkCanvas* c, const Ctx& x) {
  c->drawRect(area(), fillP(x.th.panel));
  if (!scorer || !scorer->sc.on || !fS->song()) return;
  paintStrip(c, x);
  if (scorer->missing()) {
    const std::string t = "Film not found: click to look for it";
    textAt(c, x, t, std::max(8.f, xOf(0) + 8), kH - 10, 12, x.th.warn);
  }
  if (!scorer->sc.needs.empty() || fRows) paintNeeds(c, x);
  c->drawRect(SkRect::MakeLTRB(area().left(), bounds().height() - 1, area().right(), bounds().height()), fillP(x.th.line));
}

void FilmRow::paintLines(SkCanvas* c, const Ctx& x, const SkRect& a) const {
  if (!scorer || hidden() || !scorer->sc.on) return;
  if (scorer->sc.room)  // the music goes down there
    for (const Need& n : scorer->sc.needs) {
      if (n.kind != Sound::Speech) continue;
      const SkRect r = SkRect::MakeLTRB(std::round(xOf(n.a)), a.top(), std::round(xOf(n.b)), a.bottom());
      if (r.right() < a.left() || r.left() > a.right()) continue;
      const SkColor col = soundCol(x.th, Sound::Speech);
      c->drawRect(r, fillP(withAlpha(col, 0.08f)));
      for (float q : {r.left(), r.right() - 1}) c->drawRect(SkRect::MakeXYWH(q, a.top(), 1, a.height()), fillP(withAlpha(col, 0.25f)));
    }
  for (const Moment& m : scorer->sc.moments) {
    const float at = std::round(xOf(m.s));
    const SkColor col = kindCol(x.th, m.kind);
    if (m.kind == Kind::Silence && m.len > 0) c->drawRect(SkRect::MakeLTRB(at, a.top(), xOf(m.s + m.len), a.bottom()), fillP(withAlpha(col, 0.10f)));
    if (at < a.left() || at > a.right()) continue;
    c->drawRect(SkRect::MakeXYWH(at, a.top(), 1, a.height()), fillP(withAlpha(col, m.id == scorer->picked ? 0.75f : m.must ? 0.45f : 0.28f)));
  }
}

std::string FilmRow::hintAt(SkPoint p) const {
  if (!scorer || !scorer->sc.on) return {};
  if (scorer->missing()) return "Click to look for film";
  if (p.y() >= kH) {
    if (!fRows) return "Sounds of film · Open step Sounds to edit them";
    return needUnder(p, nullptr) >= 0 ? "Drag to move · Double-click when it is done · Right-click for more" : "Drag to add a sound";
  }
  if (scorer->drawMood) return "Drag mood line · Double-click to add a point · Right-click removes it";
  if (const int i = flagUnder(p); i >= 0) return moment(scorer->sc.moments[(size_t)i]) + " · Drag to move · Alt: Off frames and cuts · Double-click: Must or nice · Right-click for more";
  if (p.y() > frameH()) return "Film's own sound · Drag to wind film";
  return "Drag to wind film · Double-click to add a moment";
}

bool FilmRow::key(const KeyEvent& e) {
  if (!scorer || !scorer->sc.on) return false;
  if (e.key == Key::M && !(e.mods & (kPrimary | kAlt))) { scorer->tap(); return true; }
  if (scorer->picked.empty()) return false;
  if (e.key == Key::Delete || e.key == Key::Backspace) { scorer->remove(scorer->picked); return true; }
  if (e.key == Key::Escape) { scorer->pick(""); return true; }
  const int i = scorer->sc.moment(scorer->picked);
  if (i >= 0 && (e.key == Key::Left || e.key == Key::Right)) {  // frame by frame
    Moment m = scorer->sc.moments[(size_t)i];
    m.s = scorer->sc.frame(m.s + (e.key == Key::Left ? -1 : 1) * (e.mods & kShift ? 10 : 1) / scorer->sc.fps);
    scorer->setMoment(m, "Move moment");
    scorer->go(m.s);
    return true;
  }
  return false;
}

bool FilmRow::pointer(const PointerEvent& e, SkPoint p) {
  if (!scorer || !scorer->sc.on || !fS->song()) return false;
  Score& sc = scorer->sc;
  const SkPoint win{winRect().left() + p.x(), winRect().top() + p.y()};
  const bool free = e.mods & kAlt;
  if (e.kind == PointerEvent::Down) {
    if (scorer->missing()) { if (e.button == 0) scorer->choose(); return true; }
    focus();
    int edge = 0;
    const int f = p.y() < kH ? flagUnder(p) : -1, n = needUnder(p, &edge);
    const double s = std::clamp(secAt(p.x()), 0.0, sc.dur);
    if (scorer->drawMood && p.y() < kH) {
      const int m = moodUnder(p);
      if (e.button == 1) { if (m >= 0) { sc.mood.erase(sc.mood.begin() + m); scorer->write("Remove mood point"); } return true; }
      if (e.button) return false;
      fI = m;
      if (m < 0 && e.clicks >= 2) {
        sc.mood.push_back({s, std::clamp((kH - 5 - p.y()) / (kH - 10.0), 0.0, 1.0)});
        sc.sort();
        for (int i = 0; i < (int)sc.mood.size(); ++i) if (sc.mood[(size_t)i].s == s) fI = i;
        scorer->write("Add mood point");
        fI = -1;
        return true;
      }
      fG = m >= 0 ? G::Mood : G::Wind;
      fP0 = p;
      fMoved = false;
      if (m < 0) scorer->go(s);
      return true;
    }
    if (f >= 0 || n >= 0) fId = f >= 0 ? sc.moments[(size_t)f].id : sc.needs[(size_t)n].id;
    if (e.button == 1) {
      if (f >= 0 || n >= 0) { scorer->pick(fId); openMenu(*window(), scorer->menu(fId), win); }
      else openMenu(*window(), scorer->menu(""), win);
      return true;
    }
    if (e.button) return false;
    fP0 = p;
    fMoved = false;
    if (f >= 0) {
      scorer->pick(fId);
      if (e.clicks >= 2) { Moment m = sc.moments[(size_t)f]; m.must = !m.must; scorer->setMoment(m, m.must ? "Must land" : "Nice to land"); fG = G::None; return true; }
      fG = G::Flag;
      fS0 = sc.moments[(size_t)f].s;
      scorer->go(fS0);
      return true;
    }
    if (n >= 0) {
      scorer->pick(fId);
      Need q = sc.needs[(size_t)n];
      if (e.clicks >= 2) { q.done = !q.done; scorer->setNeed(q, q.done ? "Sound done" : "Sound open"); fG = G::None; return true; }
      fG = edge < 0 ? G::NeedL : edge > 0 ? G::NeedR : G::Need;
      fS0 = s;
      fA0 = q.a;
      fB0 = q.b;
      return true;
    }
    if (fRows && p.y() >= kH) {
      fG = G::NewNeed;
      fI = std::clamp((int)((p.y() - kH) / kRow), 0, kSounds - 1);
      fS0 = snapped(s, free);
      return true;
    }
    // the end of a silence
    for (const Moment& m : sc.moments)
      if (m.kind == Kind::Silence && m.len > 0 && p.y() > kFlag && std::fabs(xOf(m.s + m.len) - p.x()) < 6) { fG = G::Tail; fId = m.id; scorer->pick(fId); return true; }
    if (e.clicks >= 2) { fG = G::None; scorer->addMoment(Kind::Action, snapped(s, free)); return true; }
    fG = G::Wind;
    scorer->pick("");
    scorer->go(s);
    return true;
  }
  if (e.kind == PointerEvent::Move && fG != G::None && window() && window()->captured() == this) {
    if (!fMoved && std::hypot(p.x() - fP0.x(), p.y() - fP0.y()) < 3) return true;
    fMoved = true;
    const double s = std::clamp(secAt(p.x()), 0.0, sc.dur);
    if (fG == G::Wind) scorer->go(s);
    else if (fG == G::Flag) {
      if (const int i = sc.moment(fId); i >= 0) {
        const double at = snapped(secAt(xOf(fS0) + p.x() - fP0.x()), free);
        sc.moments[(size_t)i].s = at;
        sc.sort();
        scorer->go(at);
      }
    } else if (fG == G::Tail) {
      if (const int i = sc.moment(fId); i >= 0) sc.moments[(size_t)i].len = std::max(0.1, snapped(s, free) - sc.moments[(size_t)i].s);
    } else if (fG == G::Mood && fI >= 0 && fI < (int)sc.mood.size()) {
      const double lo = fI ? sc.mood[(size_t)fI - 1].s + 0.02 : 0, hi = fI + 1 < (int)sc.mood.size() ? sc.mood[(size_t)fI + 1].s - 0.02 : sc.dur;
      sc.mood[(size_t)fI] = {std::clamp(s, lo, std::max(lo, hi)), std::clamp((kH - 5 - p.y()) / (kH - 10.0), 0.0, 1.0)};
    } else if (const int i = sc.need(fId); i >= 0 && (fG == G::Need || fG == G::NeedL || fG == G::NeedR)) {
      Need& q = sc.needs[(size_t)i];
      const double least = 1 / sc.fps;
      if (fG == G::NeedL) q.a = std::clamp(snapped(s, free), 0.0, fB0 - least);
      else if (fG == G::NeedR) q.b = std::clamp(snapped(s, free), fA0 + least, sc.dur);
      else {
        const double len = fB0 - fA0, a = std::clamp(snapped(fA0 + s - fS0, free), 0.0, sc.dur - len);
        q.a = a;
        q.b = a + len;
        q.kind = (Sound)std::clamp((int)((p.y() - kH) / kRow), 0, kSounds - 1);
      }
      sc.sort();
    } else if (fG == G::NewNeed) {
      if (sc.need("new") < 0) { Need q; q.id = "new"; q.kind = (Sound)fI; sc.needs.push_back(q); }
      Need& q = sc.needs[(size_t)sc.need("new")];
      const double b = snapped(s, free);
      q.a = std::min(fS0, b);
      q.b = std::max(fS0, b);
    }
    invalidate();
    return true;
  }
  if (e.kind == PointerEvent::Up) {
    const G g = fG;
    fG = G::None;
    if (!fMoved) return true;
    fMoved = false;
    if (g == G::Flag) scorer->write("Move moment");
    else if (g == G::Tail) scorer->write("Silence length");
    else if (g == G::Mood) scorer->write("Mood line");
    else if (g == G::Need || g == G::NeedL || g == G::NeedR) scorer->write("Move sound");
    else if (g == G::NewNeed) {
      const int i = sc.need("new");
      if (i < 0) return true;
      const Need q = sc.needs[(size_t)i];
      sc.needs.erase(sc.needs.begin() + i);
      if (q.b - q.a > 0.05) scorer->addNeed(q.kind, q.a, q.b);
    }
    return true;
  }
  return false;
}

// ============================================================================================ its head

void FilmHead::clock() {
  const std::string t = scorer && scorer->sc.on ? scorer->sc.clock(std::clamp(scorer->now(), 0.0, scorer->sc.dur)) : "";
  if (t != fClock) { fClock = t; invalidate(); }
}

void FilmHead::paint(SkCanvas* c, const Ctx& x) {
  SkPaint card = fillP(x.th.panel2);
  const float r = ArrHeaders::masterR(), W = bounds().width();
  c->drawRoundRect(bounds().makeInset(0, ArrHeaders::cardGap()), r, r, card);
  if (!scorer || !scorer->sc.on) return;
  drawIcon(c, Pic::Film, SkRect::MakeXYWH(10, 10, 15, 15), x.th.lab);
  drawIcon(c, Pic::Eye, SkRect::MakeXYWH(W - 28, 10, 16, 16), scorer->pictureShown() ? x.th.accent : x.th.mut);
  c->save();
  c->clipRect(SkRect::MakeLTRB(30, 0, W - 32, FilmRow::kH));
  textAt(c, x, scorer->sc.name, 31, 22, x.th.fs2, x.th.ink);
  c->restore();
  textAt(c, x, fClock, 11, 44, 13, x.th.lab, true);
  if (!fS->filmRow || !fS->filmRow->rows()) return;
  for (int k = 0; k < kSounds; ++k) {
    const float y = FilmRow::kH + FilmRow::kRow * (float)k;
    int open = 0;
    for (const Need& n : scorer->sc.needs) open += (int)n.kind == k && !n.done;
    drawIcon(c, (Sound)k, SkRect::MakeXYWH(11, y + 1.5f, 12, 12), soundCol(x.th, (Sound)k));
    textAt(c, x, soundName((Sound)k), 28, y + 11, 10, x.th.lab);
    if (open) { const std::string t = std::to_string(open) + " open"; textAt(c, x, t, W - 12 - textW(x, t, 10), y + 11, 10, x.th.warn); }
  }
}

bool FilmHead::pointer(const PointerEvent& e, SkPoint p) {
  if (e.kind != PointerEvent::Down || !scorer) return false;
  if (e.button == 1) { openMenu(*window(), scorer->menu(""), {winRect().left() + p.x(), winRect().top() + p.y()}); return true; }
  if (p.x() > bounds().width() - 34 && p.y() < 32) scorer->showPicture(!scorer->pictureShown());
  return true;
}

}  // namespace fn::video
