// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: see desktops.h.
#include "core/desktops.h"

#include <algorithm>
#include <cmath>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/anim.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "mixer/mixer.h"

namespace fn {

Desktops::Desktops(AppCore& a, std::unique_ptr<DeskSystem> sys) : fA(a), fSys(std::move(sys)) {
  fA.ui().slide = [this](SkCanvas* c, const std::function<void(float)>& live) { return draw(c, live); };
  if (fA.arrangement()) fA.arrangement()->mixerLeaves = [this] { return leaveMixer(); };
}

Desktops::~Desktops() {
  if (fOn) fSys->end(0, fTree);
  fA.ui().slide = nullptr;
  if (fA.arrangement()) fA.arrangement()->mixerLeaves = nullptr;
}

bool Desktops::open(bool fingers) {
  if (fOn && fAll) return false;
  if (fOn) {  // caught before it came to rest: it goes on from where it is
    fStart = fRest ? fTo : fStart;
    fRest = fDrop = false;
    return true;
  }
  ui::ArrangeScreen* s = fA.arrangement();
  if (!s || (fingers && fA.ui().captured()) || !fA.ui().still()) return false;  // something is dragged, or there is no picture yet
  for (ui::View* l : fA.ui().layers()) if (l->wholeWindow) return false;  // the start picture
  if (s->mixer()->onDesk() && s->mixer()->hidden()) s->mixerDesk(false);  // its song was closed
  fTree = s->mixer()->onDesk() ? kMixer : kSong;
  fDesks = {kSong};
  if (s->song() && !fA.noSong()) fDesks.push_back(kMixer);
  for (uint64_t p : fSys->programs()) fDesks.push_back(p);
  const uint64_t front = fSys->front(), at = front ? front : fTree;
  const auto it = std::find(fDesks.begin(), fDesks.end(), at);
  if (it == fDesks.end()) return false;  // a window that is no desktop has the screen
  fStart = fTo = int(it - fDesks.begin());
  fX = fStart;
  fA.ui().closeLayersAbove(nullptr);  // menus
  fOn = true;
  fRest = fDrop = fCovered = false;
  auto panels = fSys->begin(front, fTree);
  if (!front) fPanels[fTree] = std::move(panels);
  return true;
}

void Desktops::swipeBegin(double) {
  fFingers = true;
  fMine = false;
  fSumX = fSumY = 0;
  fPath.clear();
}

double Desktops::held(double raw) const {
  const double last = fDesks.size() - 1.0, lo = std::max(0.0, fStart - 1.0), hi = std::min(last, fStart + 1.0);
  const auto give = [](double over) { return 0.12 * (1 - 1 / (over * 3 + 1)); };
  if (raw < lo) return lo > 0 ? lo : -give(lo - raw);
  if (raw > hi) return hi < last ? hi : hi + give(raw - hi);
  return raw;
}

void Desktops::swipeMove(float dx, float dy, double t) {
  if (!fFingers) return;
  if (fMine && fAll) { allMove(dx, dy, t); return; }
  if (!fMine) {
    fSumX += dx;
    fSumY += dy;
    if (std::hypot(fSumX, fSumY) < 1.5f) return;
    if (fOn && fAll) { fMine = true; fORest = false; fORaw = fO; fAcross = 0; return; }  // down again, or to another one
    if (std::fabs(fSumY) > std::fabs(fSumX)) {
      if (fSumY > 0 || fOn || !open(true)) { fFingers = false; return; }
      fMine = fAll = true;
      fO = fORaw = 0;
      fORest = false;
      fPick = fStart;
      fHot = -1;
      fAcross = 0;
      return;
    }
    if (!open(true)) { fFingers = false; return; }
    fMine = true;
    fRaw = fX;
    dx = 0;
  }
  fRaw -= dx / kTravel;  // fingers to the left bring what is on the right
  // past the end by more than it can give: turning back is felt at once
  fRaw = std::clamp(fRaw, -1.0, (double)fDesks.size());
  fX = held(fRaw);
  fPath.push_back({t, fRaw});
  while (fPath.size() > 2 && t - fPath.front().t > 0.1) fPath.pop_front();
  fA.ui().presentNext();
}

void Desktops::swipeEnd(double t, bool cancelled) {
  const bool mine = fMine;
  fFingers = fMine = false;
  if (!mine || !fOn) return;
  if (fAll) { allEnd(t, cancelled); return; }
  double v = 0;  // desktops a second; fingers that rested before they were lifted have none
  if (!cancelled && fPath.size() > 1 && t - fPath.back().t < 0.06 && fPath.back().t - fPath.front().t > 0.004)
    v = (fPath.back().x - fPath.front().x) / (fPath.back().t - fPath.front().t);
  const double roll = fX - fStart + v * 0.18;  // where it would roll to
  settle(fStart + (roll > 0.5 ? 1 : roll < -0.5 ? -1 : 0), v);
}

void Desktops::settle(int to, double v) {
  fTo = std::clamp(to, 0, (int)fDesks.size() - 1);
  fD = fX - fTo;
  // never so fast that it shoots past: what lies behind it would flash up
  const double most = kSpring * std::fabs(fD);
  fV = std::clamp(v, fD < 0 ? 0.0 : -most, fD < 0 ? most : 0.0);
  fT0 = -1;
  fRest = true;
  fDrop = false;
  fA.ui().presentNext();
}

bool Desktops::step(int by) {
  if (fFingers && fMine) return false;
  if (fOn && fAll) { const int was = fPick; fPick = std::clamp(fPick + by, 0, (int)fDesks.size() - 1); fA.ui().presentNext(); return fPick != was; }
  double v = 0;
  if (fOn && fRest && fT0 >= 0) v = (fV - kSpring * (fV + kSpring * fD) * (fNow - fT0)) * std::exp(-kSpring * (fNow - fT0));
  if (!open(false)) return false;
  const int to = std::clamp(fStart + by, 0, (int)fDesks.size() - 1);
  const bool moves = to != fStart || std::fabs(fX - to) > 1e-6;
  settle(to, v);
  if (ui::Tween::instant) fX = to, fD = fV = 0;
  return moves;
}

bool Desktops::leaveMixer() {
  if (fOn && fAll) return true;
  if (!fOn && !step(-1)) fA.arrangement()->mixerDesk(false);
  return true;
}

void Desktops::turn(uint64_t desk) {
  if (desk == fTree) return;
  fStill[fTree] = fA.ui().still();
  fA.arrangement()->mixerDesk(desk == kMixer);
  fTree = desk;
}

void Desktops::look() {
  const int n = (int)fDesks.size(), a = std::clamp((int)std::floor(fX), 0, n - 1), b = std::clamp((int)std::ceil(fX), 0, n - 1);
  for (int k : {a, b})
    if (const uint64_t d = fDesks[k]; tree(d) && d != fTree && !fStill.count(d)) turn(d);
}

void Desktops::frame(double now) {
  if (!fOn || now == fNow) { fNow = now; return; }
  const double before = fNow;
  fNow = now;
  if (fDrop) { close(); return; }  // the last picture was shown at its place
  if (fAll) { allFrame(now); return; }
  if (fRest) {
    if (fT0 < 0) fT0 = now - std::clamp(now - before, 0.0, 1 / 60.0);
    const double t = now - fT0, e = std::exp(-kSpring * t);
    const double off = (fD + (fV + kSpring * fD) * t) * e;
    fX = fTo + off;
    if (std::fabs(off) < 0.0004) {
      fX = fTo;
      fDrop = true;
      if (tree(fDesks[fTo])) turn(fDesks[fTo]);
    }
    fA.ui().presentNext();
  }
  look();
}

void Desktops::close() {
  const uint64_t at = fDesks[fTo];
  fOn = fRest = fDrop = fAll = fORest = false;
  fO = 0;
  fX = fTo;
  fStill.clear();
  fCovered = !tree(at);
  fSys->end(tree(at) ? 0 : at, fTree);
  if (tree(at)) fA.ui().presentNext();  // else its picture stands until the program itself is there
}

bool Desktops::draw(SkCanvas* c, const std::function<void(float)>& live) {
  if (!fOn) return false;
  if (fAll && !fDrop) { allDraw(c); return true; }
  const SkISize sz = c->getBaseLayerSize();
  const float gap = std::round(20 * fA.lastScale()), wide = sz.width() + gap;
  c->clear(0xff050507);  // colour: the gap between two desktops, nearly black in every theme
  SkPaint p;
  p.setBlendMode(SkBlendMode::kSrc);
  p.setColorFilter(fA.ui().veil());
  const int n = (int)fDesks.size(), a = std::clamp((int)std::floor(fX), 0, n - 1), b = std::clamp((int)std::ceil(fX), 0, n - 1);
  for (int k = a; k <= b; ++k) {
    const uint64_t d = fDesks[k];
    const float x = std::round(float(k - fX) * wide);
    if (std::fabs(x) >= sz.width()) continue;
    if (!tree(d)) { fSys->draw(c, d, x); continue; }
    if (d == fTree) live(x);
    else if (const auto it = fStill.find(d); it != fStill.end() && it->second) c->drawImage(it->second.get(), x, 0, SkSamplingOptions(), &p);
    for (const DeskPanel& q : fPanels[d]) if (q.pic) c->drawImage(q.pic.get(), x + q.x, (float)q.y);
    fSys->windows(c, d, x);
  }
  return true;
}

}  // namespace fn
