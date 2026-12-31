// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Tape & Vinyl's picture. Above, what the medium does to the tone: the lift in the lows and the top that goes,
// with the noise floor under it. Below, how the pitch sways over two seconds. Drag the dots: head bump, wear, hiss, wobble.
#include <algorithm>
#include <cmath>

#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
struct Box {
  float L, R, T, B, mid, swing;  // the tone graph, and the line the pitch sways about
  double wob, hiss, bump, age, bumpHz, topHz, lowHz, wow, flut;
  Box(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    L = 12; R = z.width() - 12; T = 22; B = z.height() - 76; mid = z.height() - 30; swing = 22;
    wob = clampd(v("wobble", 30) / 100, 0, 1); hiss = clampd(v("hiss", 20) / 100, 0, 1);
    bump = clampd(v("bump", 35) / 100, 0, 1); age = clampd(v("wear", 30) / 100, 0, 1);
    const std::string m = v.text("medium", "tape");  // as dev_wear.h kMedia
    const bool cass = m == "cass", vin = m == "vinyl";
    bumpHz = vin ? 60 : cass ? 120 : 90; topHz = vin ? 6000 : cass ? 4200 : 7000; lowHz = vin ? 30 : cass ? 45 : 20;
    wow = vin ? .5556 : cass ? .9 : .55; flut = vin ? 6 : cass ? 12.5 : 9;
  }
  float x(double hz) const { return L + (R - L) * (float)(std::log(clampd(hz, 20, 20000) / 20) / std::log(1000.)); }
  float y(double db) const { return T + (B - T) * (float)((10 - clampd(db, -30, 10)) / 40); }
  double top() const { return 20000 * std::pow(topHz / 20000, age); }
  double db(double hz) const {
    const double o = std::log(hz / bumpHz) / std::log(2.), lp = hz / top(), hp = lowHz / hz;
    return 7 * bump * std::exp(-o * o / 1.2) - 10 * std::log10(1 + std::pow(lp, 4)) - 10 * std::log10(1 + std::pow(hp, 4));
  }
  float sway(double sec, double deep) const {  // the head's way, drawn
    return (float)(deep * deep * std::sin(2 * M_PI * wow * sec) + deep * .22 * std::sin(2 * M_PI * flut * sec));
  }
};

void wearPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Box X(a.d, a.s, z);
  const SkColor col = a.col;
  for (double hz : {100., 1000., 10000.}) {
    vline(c, X.x(hz), X.T, X.B, stroke(white(.06f), 1));
    text(c, a, num::hz(hz), X.x(hz), X.B + 9, white(.3f), 8, 1);
  }
  hline(c, X.y(0), X.L, X.R, stroke(white(.16f), 1, true, 2, 3));
  SkPathBuilder line;
  for (int i = 0; i <= 120; ++i) {
    const double hz = 20 * std::pow(1000., i / 120.);
    if (i) line.lineTo(X.x(hz), X.y(X.db(hz))); else line.moveTo(X.x(hz), X.y(X.db(hz)));
  }
  c->save();
  c->clipRect(SkRect::MakeLTRB(X.L, X.T, X.R, X.B));
  if (X.hiss > 0) c->drawRect(SkRect::MakeLTRB(X.x(400), X.B - (X.B - X.T) * .3f * (float)X.hiss, X.R, X.B), fill(white(.10f)));
  area(c, line, X.L, X.R, X.B, down(X.T, X.B, withAlpha(col, .30f), withAlpha(col, .03f)), stroke(col, 2));
  c->restore();
  text(c, a, "Tone", X.L, 13, col, 9.5f, 0, true);
  text(c, a, "top to " + num::hz(X.top()), X.L + 40, 13, white(.5f), 9, 0);
  hline(c, X.mid, X.L, X.R, stroke(white(.12f), 1));
  text(c, a, "Pitch sway", X.L, X.mid - X.swing - 1, fxc::kAmber, 9.5f, 0, true);
  if (a.under) return;
  SkPathBuilder w;
  for (int i = 0; i <= 200; ++i) {
    const double sec = i / 100.;
    const float px = X.L + (X.R - X.L) * i / 200.f, py = X.mid - X.swing * .8f * X.sway(sec, X.wob);
    if (i) w.lineTo(px, py); else w.moveTo(px, py);
  }
  c->drawPath(w.detach(), stroke(fxc::kAmber, 1.6f));
}

bool wearTold(const std::vector<float>& r) { return r.size() >= 4 && (r[0] > kQuiet || r[1] > kQuiet); }
// the sway moves as the head does now: a dot on the line, and the level that comes out
void wearMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  if (a.heard->report.size() < 4) return;
  const Box X(a.d, a.s, z);
  const double now = a.heard->now, span = 2;
  SkPathBuilder w;
  for (int i = 0; i <= 200; ++i) {
    const double sec = now - span + i / 100.;
    const float px = X.L + (X.R - X.L) * i / 200.f, py = X.mid - X.swing * .8f * X.sway(sec, X.wob);
    if (i) w.lineTo(px, py); else w.moveTo(px, py);
  }
  c->drawPath(w.detach(), stroke(fxc::kAmber, 1.6f));
  c->drawCircle(X.R, X.mid - X.swing * .8f * X.sway(now, X.wob), 3.5f, fill(SK_ColorWHITE));
  if (a.heard->rep(3) > .03) text(c, a, "dropout", X.R, X.mid + X.swing, fxc::kAmber, 9, 2);
}

void wearHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Box X(d, s, z);
  o.push_back(handle("bump", X.x(X.bumpHz), X.y(X.db(X.bumpHz)), d.color, fmt("Head bump %.0f %%", X.bump * 100), {"bump"},
                     [X](DeviceState& s, SkPoint, SkPoint q) { s.v["bump"] = clampd(X.bump * 100 - q.y(), 0, 100); }));
  o.push_back(handle("wear", X.x(X.top()), X.y(X.db(X.top())), d.color, fmt("Wear %.0f %%", X.age * 100), {"wear"},
                     [X](DeviceState& s, SkPoint, SkPoint q) { s.v["wear"] = clampd(X.age * 100 - q.x() / (X.R - X.L) * 500, 0, 100); }));
  PicHandle h = handle("hiss", X.R - 14, X.B - (X.B - X.T) * .3f * (float)X.hiss, fxc::kSoft, fmt("Hiss %.0f %%", X.hiss * 100), {"hiss"},
                       [X](DeviceState& s, SkPoint p, SkPoint) { s.v["hiss"] = clampd((X.B - p.y()) / ((X.B - X.T) * .3f) * 100, 0, 100); });
  h.look = PicHandle::Ring;
  o.push_back(h);
  o.push_back(handle("wobble", X.L + 14, X.mid - X.swing * .8f * (float)(X.wob * X.wob), fxc::kAmber, fmt("Wobble %.0f %%", X.wob * 100), {"wobble"},
                     [X](DeviceState& s, SkPoint p, SkPoint) { s.v["wobble"] = std::sqrt(clampd((X.mid - p.y()) / (X.swing * .8f), 0, 1)) * 100; }));
}
}  // namespace

void wearPics(std::map<std::string, InstPic>& o) {
  InstPic p{300, wearPaint, wearHandles};
  p.told = wearTold;
  p.move = wearMove;
  o["wear"] = p;
}
}  // namespace fn::dev
