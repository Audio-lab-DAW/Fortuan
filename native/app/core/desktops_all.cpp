// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: all desktops at once, small, as Mission Control on a Mac (Ilja, 29 Dec 2026). See desktops.h.
//   Think of all desktops lying side by side on a table: the way there is a step back from the one that was seen, the way back
//   a step up to the one that was chosen. So everything moves together, and the fingers hold it at any height.
#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/desktops.h"
#include "core/ui/anim.h"
#include "core/ui/materials.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "mixer/mixer.h"
#include "mixer/mixer_look.h"

namespace fn {

// the small pictures: up to three in a row, in the window's shape, all of one size
SkRect Desktops::place(int k, float w, float h) const {
  const int n = std::max(1, (int)fDesks.size()), across = n <= 3 ? n : n <= 4 ? 2 : n <= 9 ? 3 : 4, rows = (n + across - 1) / across;
  const float gap = 36, name = 34, side = 56;
  const float s = std::min({0.6f, (w - 2 * side - (across - 1) * gap) / (across * w), (h - 2 * side - rows * name - (rows - 1) * gap) / (rows * h)});
  const float cw = w * s, ch = h * s, high = rows * (ch + name) + (rows - 1) * gap;
  const int r = k / across, in = std::min(across, n - r * across);
  const float left = (w - in * cw - (in - 1) * gap) / 2;
  return SkRect::MakeXYWH(left + (k % across) * (cw + gap), (h - high) / 2 + r * (ch + name + gap), cw, ch);
}
SkRect Desktops::card(int k) const { return place(k, fW, fH); }
int Desktops::cardAt(float x, float y) const {
  for (int k = 0; k < (int)fDesks.size(); ++k) if (card(k).contains(x, y)) return k;
  return -1;
}

bool Desktops::all() {
  if (fFingers && fMine) return false;
  if (fOn && fAll) { allSettle(fO > 0.5 && fOTo == 1 ? 0 : 1, 0); return true; }
  if (fOn || !open(false)) return false;
  fAll = true;
  fO = 0;
  fPick = fStart;
  fHot = -1;
  allSettle(1, 0);
  return true;
}

void Desktops::allMove(float dx, float dy, double t) {
  if (fO > 0.98 && std::fabs(dx) > std::fabs(dy)) {  // sideways: to another one, 20 mm each
    fAcross += dx;
    if (std::fabs(fAcross) > 20) { fPick = std::clamp(fPick + (fAcross < 0 ? 1 : -1), 0, (int)fDesks.size() - 1); fAcross = 0; fA.ui().presentNext(); }
    return;
  }
  fORaw = std::clamp(fORaw - dy / kUp, -0.3, 1.3);
  fO = std::clamp(fORaw, 0.0, 1.0);
  fPath.push_back({t, fORaw});
  while (fPath.size() > 2 && t - fPath.front().t > 0.1) fPath.pop_front();
  fA.ui().presentNext();
}
void Desktops::allEnd(double t, bool cancelled) {
  double v = 0;
  if (!cancelled && fPath.size() > 1 && t - fPath.back().t < 0.06 && fPath.back().t - fPath.front().t > 0.004) v = (fPath.back().x - fPath.front().x) / (fPath.back().t - fPath.front().t);
  allSettle(fO + v * 0.18 > 0.5 ? 1 : 0, v);
}
void Desktops::allSettle(double to, double v) {
  fOTo = to;
  fOD = fO - to;
  const double most = kSpring * std::fabs(fOD);  // never past its place
  fOV = std::clamp(v, fOD < 0 ? 0.0 : -most, fOD < 0 ? most : 0.0);
  fOT0 = -1;
  fORest = true;
  if (ui::Tween::instant) fO = to, fOD = fOV = 0;
  fA.ui().presentNext();
}
void Desktops::choose(int k) {
  fPick = std::clamp(k, 0, (int)fDesks.size() - 1);
  allSettle(0, 0);
}

void Desktops::allFrame(double now) {
  if (fORest && !fDrop) {
    if (fOT0 < 0) fOT0 = now - 1 / 120.0;
    const double t = now - fOT0, off = (fOD + (fOV + kSpring * fOD) * t) * std::exp(-kSpring * t);
    fO = std::clamp(fOTo + off, 0.0, 1.0);
    if (std::fabs(off) < 0.0004) {
      fO = fOTo;
      fORest = fO == 0;  // still moving until close()
      if (fO == 0) {  // it fills the screen: the desktop itself takes the picture's place
        fTo = fPick;
        fX = fTo;
        fDrop = true;
        if (tree(fDesks[fTo])) turn(fDesks[fTo]);
      }
    }
    fA.ui().presentNext();
  }
  if (fDrop) return;
  // song and Mixer are one view tree: each is painted once, then its picture stands
  for (const uint64_t d : fDesks) if (tree(d) && d != fTree && !fStill.count(d)) { turn(d); fA.ui().presentNext(); break; }
}

void Desktops::allDraw(SkCanvas* c) {
  const SkISize sz = c->getBaseLayerSize();
  const float k = fA.lastScale() > 0 ? fA.lastScale() : 1, W = (float)sz.width(), H = (float)sz.height();
  fW = W / k;
  fH = H / k;
  if (tree(fTree) && !fStill.count(fTree)) fStill[fTree] = fA.ui().still();
  c->clear(0xff050507);  // colour: behind the desktops, nearly black in every theme, as in a slide
  const float o = (float)fO;
  const int n = (int)fDesks.size();
  const auto px = [&](int i) { const SkRect r = place(i, fW, fH); return SkRect::MakeLTRB(r.left() * k, r.top() * k, r.right() * k, r.bottom() * k); };
  const SkRect home = px(fPick);  // it fills the screen at 0 and stands in its place at 1; all others go with it
  const float zoom = std::pow(W / home.width(), 1 - o), g = (W / home.width() - zoom) / (W / home.width() - 1);
  const float left = home.left() * g, top = home.top() * g;
  const ui::Ctx x{fA.ui().theme(), fA.ui().text(), fNow};
  for (int i = 0; i < n; ++i) {
    const uint64_t d = fDesks[i];
    const SkRect p = px(i);
    const SkRect r = SkRect::MakeXYWH(left + (p.left() - home.left()) * zoom, top + (p.top() - home.top()) * zoom, p.width() * zoom, p.height() * zoom);
    if (!SkRect::Intersects(r, SkRect::MakeWH(W, H))) continue;
    const float q = 12 * k * std::min(1.f, 2 * o) * r.width() / p.width() * 0.7f;
    c->save();
    c->clipRRect(SkRRect::MakeRectXY(r, q, q), true);
    c->translate(r.left(), r.top());
    c->scale(r.width() / W, r.height() / H);
    const SkSamplingOptions soft(SkFilterMode::kLinear);
    if (!tree(d)) fSys->draw(c, d, 0);
    else {
      SkPaint paint;
      paint.setColorFilter(fA.ui().veil());
      if (const auto it = fStill.find(d); it != fStill.end() && it->second) c->drawImage(it->second.get(), 0, 0, soft, &paint);
      for (const DeskPanel& w : fPanels[d]) if (w.pic) c->drawImage(w.pic.get(), (float)w.x, (float)w.y, soft);
      fSys->windows(c, d, 0);
    }
    c->restore();
    if (o <= 0) continue;
    if (i == fPick || i == fHot) {
      SkPaint ring;
      ring.setAntiAlias(true);
      ring.setStyle(SkPaint::kStroke_Style);
      ring.setStrokeWidth(2.5f * k);
      ring.setColor(ui::withAlpha(i == fPick ? x.th.accent : SK_ColorWHITE, i == fPick ? o : 0.45f * o));
      const float out = 3 * k;
      c->drawRRect(SkRRect::MakeRectXY(r.makeOutset(out, out), q + out, q + out), ring);
    }
    if (o > 0.4f) {
      const std::string say = d == kSong ? "Song" : d == kMixer ? "Mixer" : fSys->name(d);
      c->save();
      c->scale(k, k);
      ui::lookText(c, x, say, r.centerX() / k, r.bottom() / k + 24, 14, ui::withAlpha(SK_ColorWHITE, (o - 0.4f) / 0.6f * 0.9f), r.width() / k, true);
      c->restore();
    }
  }
}

bool Desktops::pointer(const PointerEvent& e) {
  if (!fOn || !fAll || fA.ui().captured()) return false;
  if (e.kind == PointerEvent::Leave) { fHot = -1; fA.ui().presentNext(); return true; }
  if (e.kind == PointerEvent::Move) {
    const int h = fO > 0.9 ? cardAt(e.x, e.y) : -1;
    if (h != fHot) { fHot = h; fA.ui().presentNext(); }
  } else if (e.kind == PointerEvent::Down && fO > 0.98 && fOTo == 1 && !(fFingers && fMine)) {
    const int h = cardAt(e.x, e.y);
    choose(h >= 0 ? h : fStart);
  }
  return true;
}
bool Desktops::key(const KeyEvent& e) {
  if (!fOn || !fAll || !e.down || (fFingers && fMine)) return false;  // what is let go is heard as always
  const int n = (int)fDesks.size(), across = n <= 3 ? n : n <= 4 ? 2 : n <= 9 ? 3 : 4;
  const auto by = [&](int d) { fPick = std::clamp(fPick + d, 0, n - 1); fA.ui().presentNext(); };
  if (fO > 0.98 && fOTo == 1) switch (e.key) {
    case Key::Escape: choose(fStart); break;
    case Key::Enter: case Key::Space: choose(fPick); break;
    case Key::Left: by(-1); break;
    case Key::Right: by(1); break;
    case Key::Up: if (fPick >= across) by(-across); break;
    case Key::Down: if (fPick + across < n) by(across); break;
    default: break;
  }
  return true;
}

}  // namespace fn
