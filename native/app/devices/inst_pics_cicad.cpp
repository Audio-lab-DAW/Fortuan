// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the picture of Cicadas (type "cicad"; instruments/cicad.cpp). A field at dusk: every cicada sits on its stem where it is
// heard, left to right, as high as its note, smaller when it is further away (core/cicada_place.h, the same seats as the sound). While one
// sings its wings are lit, as loud as it sounds. The bar at the foot is one call: how long it lasts and the steps it is cut into.
#include <algorithm>
#include <cmath>

#include "../../engine/core/cicada_place.h"
#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr SkColor kDuskTop = 0xff10182c, kDuskLow = 0xff3a2c3c, kStem = 0xff2c3a2a, kBody = 0xff7f8a4e, kGlass = 0xffc9d6c4, kEye = 0xffc4563c, kLit = 0xffffd98a;  // colour: a field after sunset
constexpr double kHome[6] = {108.1, 87.7, 110, 105, 87.6, 112};  // as in the engine

int songOf(const V& v) {
  static constexpr const char* k[6] = {"hum", "pharaoh", "ticks", "evening", "siren", "rattle"};
  const std::string s = v.text("song", "hum");
  for (int i = 0; i < 6; ++i) if (s == k[i]) return i;
  return 0;
}
struct Field {
  float w, h, base, L = 14, R;
  double lo, hi;
  Field(SkSize z, const V& v) : w(z.width()), h(z.height()), base(z.height() - 26), R(z.width() - 14) {
    const double home = kHome[songOf(v)] + v("reg", 0);
    lo = home - 10 - 12 * std::round(v("oct", 0));
    hi = home + 10;
  }
  float x(double side, double width) const { return w / 2 + (w / 2 - 20) * (float)(side * (.25 + .75 * width / 100)); }
  float y(double note) const { return (float)(base - 26 - (base - 62) * clampd((note - lo) / (hi - lo), 0, 1)); }
  // the ring: across = Together, up = Distance
  float gx(double tog) const { return L + 14 + (R - L - 28) * (float)tog / 100; }
  float gy(double depth) const { return base - 12 - (base - 62) * (float)depth / 100; }
  float cx(double call) const { return L + (R - L) * (float)call / 100; }
};

// one insect from above, clinging to its stem with its head up; lit 0..1 opens the wings and lights them
void cicada(SkCanvas* c, float x, float y, float s, float lit) {
  SkPathBuilder b, v;
  for (int q = -1; q <= 1; q += 2) {
    const float k = (float)q * s * (1 + .45f * lit);
    b.moveTo(x + .22f * k, y - .45f * s).cubicTo(x + .75f * k, y - .2f * s, x + .8f * k, y + 1.2f * s, x + .42f * k, y + 1.85f * s).cubicTo(x + .2f * k, y + 1.5f * s, x + .08f * k, y + .6f * s, x + .22f * k, y - .45f * s).close();
    v.moveTo(x + .28f * k, y - .2f * s).quadTo(x + .5f * k, y + .7f * s, x + .4f * k, y + 1.6f * s);
  }
  const SkColor wing = lit > .02f ? kLit : kGlass;
  c->drawOval(SkRect::MakeLTRB(x - .3f * s, y - .5f * s, x + .3f * s, y + 1.1f * s), fill(kBody));
  c->drawPath(b.detach(), fill(withAlpha(wing, .3f + .6f * lit)));
  if (s > 5) c->drawPath(v.detach(), stroke(withAlpha(wing, .55f), .7f));
  c->drawRRect(cornered(SkRect::MakeLTRB(x - .42f * s, y - .85f * s, x + .42f * s, y - .3f * s), .2f * s), fill(kBody));
  c->drawCircle(x - .46f * s, y - .66f * s, .17f * s, fill(kEye));
  c->drawCircle(x + .46f * s, y - .66f * s, .17f * s, fill(kEye));
}
void stem(SkCanvas* c, const Field& F, float x, float y, float s, float lean) {  // it goes on above the insect, thinner
  const float top = y - s * 2.6f;
  SkPathBuilder b;
  b.moveTo(x + lean, F.base).quadTo(x + lean * .2f, (F.base + y) / 2, x, y).lineTo(x - lean * .12f, top);
  c->drawPath(b.detach(), stroke(kStem, .5f + s * .16f));
}
void swarm(SkCanvas* c, const Field& F, const V& v, const PicArgs& a, const std::vector<float>* r) {
  const int n = (int)clampd(std::round(v("many", 20)), 1, al::cicada::kMost), seed = (int)std::round(v("seed", 1)), oct = (int)std::round(v("oct", 0));
  const bool sides = v.text("turn", "all") == "sides";
  static constexpr double kChord[3] = {-4, 0, 3};
  for (int far = 1; far >= 0; --far) for (int i = 0; i < n; ++i) {  // the far ones first
    const al::cicada::Seat q = al::cicada::seat(i, seed);
    const double z = q.z * v("depth", 40) / 100;
    if ((z > .4) != (far == 1)) continue;
    const float said = r && (size_t)i + 2 < r->size() ? (*r)[(size_t)i + 2] : 0, lit = said > 0 ? (float)clampd((said - std::floor(said)) * 1.4, 0, 1) : 0;
    const double rest = (F.hi + F.lo) / 2 + kChord[i % 3] + 6 * oct - 12 * (oct ? (i / 3) % (oct + 1) : 0) + 1.6 * q.own;
    const float x = F.x(sides ? al::cicada::apart(q.x) : q.x, v("width", 90)), y = F.y(said >= 1 ? std::floor(said) + .8 * q.own : rest), s = (float)(9.5 - 5.5 * z);
    stem(c, F, x, y, s, 9 * q.own2);
    if (lit > .05f && !ui::flatLook()) c->drawCircle(x, y, s * 1.9f, fill(withAlpha(kLit, .13f * lit)));
    cicada(c, x, y, s, lit);
  }
}
void foot(SkCanvas* c, const Field& F, const V& v, const PicArgs& a) {
  const float y = F.base + 9, x = F.cx(v("call", 80));
  c->drawRRect(cornered(SkRect::MakeLTRB(F.L, y, F.R, y + 7), 3), fill(white(.12f)));
  const float cut = (float)v("chop", 0) / 100;
  if (cut > .01f) {  // cut into its steps: the gaps let the ground through
    const float w = (F.R - F.L) / 32, on = w * (float)clampd(v("notel", 50) / 100, .05, 1);
    c->drawRRect(cornered(SkRect::MakeLTRB(F.L, y, x, y + 7), 3), fill(withAlpha(a.col, .85f * (1 - cut) + .1f)));
    for (float q = F.L; q < x - 1; q += w) c->drawRect(SkRect::MakeLTRB(q, y, std::min(x, q + on), y + 7), fill(a.col));
  } else {
    c->drawRRect(cornered(SkRect::MakeLTRB(F.L, y, x, y + 7), 3), fill(a.col));
  }
}
void ground(SkCanvas* c, const Field& F) {
  if (ui::flatLook()) c->drawRect(SkRect::MakeWH(F.w, F.h), fill(wellGround(kDuskTop)));
  else { c->drawRect(SkRect::MakeWH(F.w, F.base), down(0, F.base, kDuskTop, kDuskLow)); c->drawRect(SkRect::MakeLTRB(0, F.base, F.w, F.h), fill(kDuskTop)); }
}
void paint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const V v{a.d, a.s};
  const Field F(z, v);
  ground(c, F);
  if (!a.under) swarm(c, F, v, a, nullptr);
  if (a.thumb) return;
  static constexpr const char* kName[6] = {"Hum", "Pharaoh", "Ticks and buzz", "Evening", "Siren", "Rattle"};
  text(c, a, kName[songOf(v)] + fmt(", %.0f voices", v("many", 20)), F.L, 20, white(.62f), 10, 0, true);
  foot(c, F, v, a);
}
void move(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const V v{a.d, a.s};
  const Field F(z, v);
  swarm(c, F, v, a, a.heard->report.empty() ? nullptr : &a.heard->report);
}
void handles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const V v{d, s};
  const Field F(z, v);
  const double tog = v("tog", 85), depth = v("depth", 40), call = v("call", 80);
  PicHandle g = handle("place", F.gx(tog), F.gy(depth), d.color, "Together " + pct(tog) + ", distance " + pct(depth), {"tog", "depth"}, [=](DeviceState& q, SkPoint, SkPoint by) {
    q.v["tog"] = clampd(std::round(tog + by.x() / (F.R - F.L - 28) * 100), 0, 100);
    q.v["depth"] = clampd(std::round(depth - by.y() / (F.base - 62) * 100), 0, 100);
  });
  g.look = PicHandle::Ring;
  o.push_back(std::move(g));
  o.push_back(handle("call", F.cx(call), F.base + 12, d.color, "Call length " + pct(call), {"call"}, [=](DeviceState& q, SkPoint, SkPoint by) { q.v["call"] = clampd(std::round(call + by.x() / (F.R - F.L) * 100), 5, 100); }));
}
}  // namespace

void addPicsCicadas(std::map<std::string, InstPic>& o) {
  InstPic& p = o["cicad"];
  p.width = 300;
  p.paint = paint;
  p.handles = handles;
  p.move = move;
  p.alone = [](const std::vector<float>& r) { return r.size() > 1 && r[1] > 3e-4f; };  // it sings without notes too
  p.hear = true;
  p.hearPitch = 60;
}
}  // namespace fn::dev
