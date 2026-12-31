// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Widen's picture (Ilja's pick, 28 Dec 2026: "dots you can move"). The sound is seen from above: white is your sound,
// the two blue dots are its copies. Further out is wider, further up is later; a dot is as large as the copy is loud. The violet
// rings tell its pitch: tight ones are higher, wide ones lower. The ring round the white dot is Only above: what lies under it stays
// in the middle. Green line between the copies: in mono they cancel each other out; amber lines to the middle: you hear them there too.
#include <algorithm>
#include <cmath>
#include <memory>

#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr SkColor kSafe = 0xff64c58c;  // colour: what mono keeps, on the pictures' dark ground
constexpr double kMost = .062;  // seconds at the top

struct Stage {
  float X, B, W, H;  // the middle, the line your sound stands on, how far out and up it goes
  double width, cents, gap, above;
  int how;
  bool safe;
  Stage(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    X = z.width() / 2; B = z.height() - 46; W = z.width() * .36f; H = B - 40;
    width = clampd(v("width", 60) / 100, 0, 1); cents = clampd(v("cents", 9), 0, 40); gap = clampd(v("gap", 15), 3, 45) / 1000; above = clampd(v("above", 280), 30, 3000);
    const std::string h = v.text("how", "steady"), q = v.text("safe", "1");
    how = h == "drift" ? 1 : h == "hits" ? 2 : 0;
    safe = s.v.count("safe") ? s.v.at("safe") > 0 : q == "1" || q == "true";
  }
  float x(int side, double w) const { return X + (float)side * (12 + (W - 12) * (float)w); }
  float y(double sec) const { return B - H * (float)std::min(1.05, sec / kMost); }
  float ring() const { return 13 + 13 * (float)(std::log(above / 30) / std::log(100.)); }
};
struct Copy { double sec, cents, loud; };

void draw(SkCanvas* c, const PicArgs& a, const Stage& S, SkSize z, const Copy (&q)[2], double in, const std::vector<std::pair<double, double>>* was) {
  SkAutoCanvasRestore back(c, true);
  c->clipRect(SkRect::MakeLTRB(0, 18, z.width(), z.height()));
  const SkPoint l{S.x(-1, S.width), S.y(q[0].sec)}, r{S.x(1, S.width), S.y(q[1].sec)};
  if (S.safe) c->drawLine(l, r, stroke(kSafe, 1.8f));
  else for (SkPoint p : {l, r}) c->drawLine(p, {S.X, S.B}, stroke(num::kLevel, 1.4f, true, 4, 4));
  for (int k = 0; k < 2; ++k) {
    const SkPoint p = k ? r : l;
    c->drawLine(p.x(), S.B, p.x(), p.y(), stroke(num::kTime, 2));  // how much later
    if (was) {  // where it has been: a trail while it drifts, the places of the last hits
      int n = 0;
      double before = -1;
      for (size_t i = was->size(); i-- > 0 && n < (S.how == 2 ? 5 : 40);) {
        const double sec = k ? (*was)[i].second : (*was)[i].first;
        if (S.how == 2) { if (std::fabs(sec - before) > .0015 && std::fabs(sec - q[k].sec) > .0015) { c->drawCircle(p.x(), S.y(sec), 5, stroke(withAlpha(a.col, .6f - .1f * (float)n), 1.2f)); ++n; before = sec; } }
        else { c->drawCircle(p.x() + (k ? 1 : -1) * (float)n * .9f, S.y(sec), .9f, fill(withAlpha(a.col, .6f * (1 - (float)n / 40)))); ++n; }
      }
    }
    const float step = 6 * (float)std::exp2(-q[k].cents / 40), loud = (float)std::sqrt(clampd(q[k].loud, 0, 1));
    for (int i = 1; i <= 3; ++i) c->drawCircle(p, 7 + step * (float)i, stroke(withAlpha(num::kPitch, (.25f + .5f * loud) * (1 - .22f * (float)i)), 1.4f));
    c->drawCircle(p, 4 + 6 * loud, fill(a.col));
    c->drawCircle(p, 4 + 6 * loud, stroke(SK_ColorWHITE, 1.2f));
    num::chip(c, a, fmt(q[k].cents < 0 ? "\xE2\x88\x92%.0f ct" : "+%.0f ct", std::fabs(q[k].cents)), p.x(), std::max(30.f, p.y() - 14 - 3 * step), num::kPitch, 1);
  }
  c->drawCircle(S.X, S.B, S.ring(), stroke(num::kPitch, 1.3f));
  c->drawCircle(S.X, S.B, 5 + 6 * (float)std::sqrt(clampd(in, 0, 1)), fill(SK_ColorWHITE));
  text(c, a, num::ms(q[0].sec) + " later", 8, z.height() - 7, num::kTime, 10);
  text(c, a, num::ms(q[1].sec) + " later", z.width() - 8, z.height() - 7, num::kTime, 10, 2);
}

void widenPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Stage S(a.d, a.s, z);
  text(c, a, "White is your sound, blue are its two copies", 8, 14, white(.75f), 9.5f);
  for (double s : {.02, .04, .06}) {
    hline(c, S.y(s), 20, z.width() - 20, stroke(white(.07f), 1));
    text(c, a, num::ms(s), S.X, S.y(s) - 3, num::kQuietInk, 8.5f, 1);
  }
  hline(c, S.B, 20, z.width() - 20, stroke(white(.18f), 1));
  text(c, a, "Left", 8, z.height() - 21, num::kQuietInk, 9);
  text(c, a, "Right", z.width() - 8, z.height() - 21, num::kQuietInk, 9, 2);
  text(c, a, S.safe ? "Mono: only you" : "Mono: you and copies", S.X, z.height() - 7, S.safe ? kSafe : num::kLevel, 9.5f, 1);
  if (a.under) return;
  const Copy q[2] = {{S.gap, S.cents, .6 * S.width}, {S.gap * 1.37, -S.cents * .9, .6 * S.width}};
  draw(c, a, S, z, q, .6, nullptr);
}

bool widenTold(const std::vector<float>& r) { return r.size() >= 7 && (r[0] > kQuiet || r[1] > kQuiet || r[2] > kQuiet); }
struct Kept { std::vector<std::pair<double, double>> was; double top = 1e-3, t = 0; };
void widenMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  if (a.heard->report.size() < 7) return;
  const Stage S(a.d, a.s, z);
  if (!a.heard->kept) a.heard->kept = std::make_shared<Kept>();
  Kept& K = *std::static_pointer_cast<Kept>(a.heard->kept);
  const Heard& h = *a.heard;
  K.top = std::max({1e-3, K.top * .997, h.rep(0), h.rep(1), h.rep(2)});
  const Copy q[2] = {{h.rep(5) / 1000, h.rep(3), h.rep(1) / K.top}, {h.rep(6) / 1000, h.rep(4), h.rep(2) / K.top}};
  if (h.now > K.t) { K.was.push_back({q[0].sec, q[1].sec}); K.t = h.now; }
  if (K.was.size() > 240) K.was.erase(K.was.begin(), K.was.begin() + 60);
  draw(c, a, S, z, q, h.rep(0) / K.top, S.how ? &K.was : nullptr);
}

void widenHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Stage S(d, s, z);
  for (int side : {-1, 1}) {
    const double later = side > 0 ? 1.37 : 1;
    o.push_back(handle(side < 0 ? "left" : "right", S.x(side, S.width), S.y(S.gap * later), d.color, fmt("Stereo width %.0f %%, ", S.width * 100) + num::ms(S.gap), {"width", "gap"},
                       [S, side, later](DeviceState& s, SkPoint p, SkPoint) {
                         s.v["width"] = clampd(((float)side * (p.x() - S.X) - 12) / (S.W - 12) * 100, 0, 100);
                         s.v["gap"] = clampd((S.B - p.y()) / S.H * kMost / later * 1000, 3, 45);
                       }));
  }
  PicHandle h = handle("above", S.X, S.B - S.ring(), num::kPitch, "Only above " + num::hz(S.above), {"above"},
                       [S](DeviceState& s, SkPoint p, SkPoint) { s.v["above"] = clampd(30 * std::pow(100., (S.B - p.y() - 13) / 13), 30, 3000); });
  h.look = PicHandle::Ring;
  h.reach = 8;
  o.push_back(h);
}
}  // namespace

void widenPics(std::map<std::string, InstPic>& o) {
  InstPic p{300, widenPaint, widenHandles};
  p.told = widenTold;
  p.move = widenMove;
  o["widen"] = p;
}
}  // namespace fn::dev
