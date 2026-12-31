// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Catch's picture (30 Dec 2026), the same touch engine as the other effects' (fx_pics9.cpp).
// Lines of pitch that flow to the left, the newest sound at the right edge: white and thin what is heard, in colour what is played for it,
// in a second colour the harmony; a line is as thick as its note is loud, and the names of the notes stand where they sound now.
// While nothing sounds, three example notes show what the dials do: the ramp in is Attack, the tail is Release, the slope from
// one note to the next is Glide, the distance to the white line is Octave. Under them sound A, sound B and the wave that A to B
// makes of the two, drawn from the engine's own overtones (engine/core/catch_sounds.h).
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

#include "devices/live_kit.h"
#include "../engine/core/catch_sounds.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
namespace cn = al::catchn;
constexpr float kFoot = 46;           // the strip with the two sounds
constexpr double kSpan = 3.2;         // seconds from edge to edge
constexpr int kSlots = 8, kEach = 6, kHead = 4;
constexpr SkColor kHarm = kSoft;
constexpr float kThin = 1.3f, kHeard = .8f;   // the line of what is heard

struct Said {                         // a line of the engine's report (dev_catch.h, report())
  const std::vector<float>& r;
  bool ok() const { return r.size() >= (size_t)(kHead + kSlots * kEach); }
  float at(int slot, int k) const { return r[(size_t)(kHead + slot * kEach + k)]; }
};

struct Room {
  float L = 27, R, T = 13, B, foot0, foot1;
  // the gauge at the left edge: how loud a note is (0 = -60 dB, 100 = -10 dB), and the line under which none is played
  static constexpr float kGauge = 13;
  float levelY(double v) const { return B - 5 - (B - T - 22) * (float)(clampd(v, 0, 100) / 100); }
  double levelAt(float py) const { return clampd(100 * (B - 5 - py) / (B - T - 22), 0, 100); }
  double lo = 50, hi = 76;            // the pitches from bottom to top
  explicit Room(SkSize z) {
    R = z.width() - 34;
    B = z.height() - kFoot - 6;
    foot0 = B + 8;
    foot1 = z.height() - 7;
  }
  float y(double pitch) const { return B - 14 - (B - T - 34) * (float)((pitch - lo) / (hi - lo)); }
  double pitch(float py) const { return lo + (hi - lo) * (B - 14 - py) / (B - T - 34); }
  void fit(double a, double b) {
    if (b - a < 20) { const double m = (a + b) / 2; a = m - 10; b = m + 10; }
    lo = a - 1.5;
    hi = b + 1.5;
  }
  float bar0() const { return L + 62; }        // Blend's line, between the two sounds
  float bar1() const { return R + 25 - 62; }
};

std::string noteName(double p) {
  const int n = (int)std::lround(p);
  return std::string(pitchClass(n)) + fmt("%d", n / 12 - 1);
}
double loudWidth(double level) { return 1.2 + 6.5 * std::pow(litOf(level), 1.6); }

// ---- the example
struct Example {
  static constexpr double kNote[3] = {57, 64, 60}, kFrom[3] = {.05, .36, .67}, kTo[3] = {.33, .64, .84};
  double attack, release, glide, oct, follow, hlev, sub, bends;
  int harm[2] = {0, 0}, harms = 0;
  bool hold;
  Example(const DeviceDef& d, const DeviceState& st) {
    V v{d, st};
    attack = v("attack", 5); release = v("release", 300); glide = v("glide", 0); oct = std::lround(v("oct", 0)); follow = v("follow", 100) / 100;
    hlev = v("hlev", 70) / 100; sub = v("sub", 0) / 100; bends = v("bend", 100) / 100;
    if (const auto it = st.s.find("hold"); it != st.s.end()) hold = it->second == "1" || it->second == "true"; else hold = v("hold", 0) > 0;
    const std::string h = v.text("harm", "off");
    auto add = [&](int k) { harm[harms++] = k; };
    if (h == "3") add(4); else if (h == "5") add(7); else if (h == "35") { add(4); add(7); } else if (h == "3dn") add(-3); else if (h == "8") add(12); else if (h == "8dn") add(-12);
  }
  void range(Room& G) const {
    double a = 57, b = 64;
    for (int i = 0; i < 3; ++i) {
      const double p = kNote[i] + 12 * oct;
      a = std::min(a, p); b = std::max(b, p);
      for (int k = 0; k < harms; ++k) { a = std::min(a, p + harm[k]); b = std::max(b, p + harm[k]); }
    }
    G.fit(a, b);
  }
  // a dial's way over the picture, long for the short times: 0..1
  static double way(double v, double lo, double hi) { return std::sqrt(clampd((v - lo) / (hi - lo), 0, 1)); }
  static double back(double w, double lo, double hi) { const double q = clampd(w, 0, 1); return lo + (hi - lo) * q * q; }
  double rampEnd(int i) const { return kFrom[i] + (kTo[i] - kFrom[i]) * .92 * way(attack, 1, 2000); }
  double tailEnd(int i) const { const double room = (i < 2 ? kFrom[i + 1] + .12 : 1.) - kTo[i]; return kTo[i] + room * way(release, 20, 10000); }
  double slideEnd(int i) const { return kFrom[i] + (kTo[i] - kFrom[i]) * .9 * way(glide, 0, 1000); }
  double heard(int i, double u) const {  // the pitch that is heard: the middle note is bent, the last one trembles
    const double q = (u - kFrom[i]) / (kTo[i] - kFrom[i]);
    if (i == 1) return 1.6 * std::exp(-std::pow((q - .55) / .16, 2));
    return i == 2 && q > .35 && q < 1.0001 ? .45 * std::sin((q - .35) * 29) : 0;
  }
  static double level(int i, double u) { return std::exp(-1.5 * std::max(0., u - kFrom[i]) / (kTo[i] - kFrom[i])); }
};

// a line of pitch as one shape: x, the pitch's y, and half its thickness
struct Ribbon {
  std::vector<SkPoint> top;
  std::vector<float> half;
  void add(float x, float y, double wide) { top.push_back({x, y}); half.push_back((float)wide / 2); }
  void draw(SkCanvas* c, SkColor col) const {
    if (top.size() < 2) return;
    SkPathBuilder b;
    b.moveTo(top[0].x(), top[0].y() - half[0]);
    for (size_t i = 1; i < top.size(); ++i) b.lineTo(top[i].x(), top[i].y() - half[i]);
    for (size_t i = top.size(); i-- > 0;) b.lineTo(top[i].x(), top[i].y() + half[i]);
    b.close();
    c->drawPath(b.detach(), fill(col));
  }
};

SkColor playedCol(const PicArgs& a) { return a.col; }

void example(SkCanvas* c, const Room& G, const PicArgs& a, const Example& E, float mix) {
  const float W = G.R - G.L;
  auto X = [&](double u) { return G.L + W * (float)u; };
  if (E.sub > 0) hline(c, G.B - 3, X(Example::kFrom[0]), X(E.hold ? 1 : E.tailEnd(2)), stroke(withAlpha(kAmber, .35f + .6f * (float)E.sub), 1 + 4 * (float)E.sub));
  for (int i = 0; i < 3; ++i) {
    const double stop = E.hold ? (i < 2 ? Example::kFrom[i + 1] + .02 : 1.) : E.tailEnd(i), in = E.rampEnd(i), slide = E.slideEnd(i);
    for (int h = E.harms; h >= 0; --h) {
      if (h && E.hlev <= 0) continue;
      Ribbon r;
      const double up = 12 * E.oct + (h ? E.harm[h - 1] : 0);
      const int n = 70;
      for (int k = 0; k <= n; ++k) {
        const double u = Example::kFrom[i] + (stop - Example::kFrom[i]) * k / n, held = std::min(u, Example::kTo[i]);
        double p = Example::kNote[i] + E.heard(i, held) * E.bends;
        if (i && u < slide) { const double q = 1 - (u - Example::kFrom[i]) / (slide - Example::kFrom[i]); p += (Example::kNote[i - 1] - Example::kNote[i]) * q * q * q; }
        double w = std::pow(Example::level(i, held), E.follow);
        if (u < in) w *= (u - Example::kFrom[i]) / std::max(1e-6, in - Example::kFrom[i]);
        if (u > Example::kTo[i] && !E.hold) w *= std::pow(1 - (u - Example::kTo[i]) / std::max(1e-6, stop - Example::kTo[i]), 1.6);
        r.add(X(u), G.y(p + up), (h ? E.hlev : 1) * (.4 + 6.2 * w));
      }
      r.draw(c, withAlpha(h ? kHarm : playedCol(a), .35f + .65f * mix));
    }
  }
  for (int i = 0; i < 3; ++i) {  // what is heard, over it: seen also where both are the same pitch
    Ribbon h;
    for (int k = 0; k <= 40; ++k) { const double u = Example::kFrom[i] + (Example::kTo[i] - Example::kFrom[i]) * k / 40; h.add(X(u), G.y(Example::kNote[i] + E.heard(i, u)), kThin); }
    h.draw(c, white(kHeard));
  }
}

// ---- the strip: one wave of sound A, of sound B, and between them the blend
void oneWave(SkCanvas* c, const SkRect& r, const std::array<float, 25>& amp, const SkPaint& p) {
  constexpr int n = 56;
  float y[n + 1], top = 1e-6f;
  for (int i = 0; i <= n; ++i) {
    float s = 0;
    for (int h = 1; h <= 24; ++h) if (amp[(size_t)h] != 0) s += amp[(size_t)h] * (float)std::sin(2 * M_PI * h * i / n);
    y[i] = s;
    top = std::max(top, std::fabs(s));
  }
  SkPathBuilder b;
  for (int i = 0; i <= n; ++i) { const SkPoint q{r.left() + r.width() * i / n, r.centerY() - r.height() * .46f * y[i] / top}; if (i) b.lineTo(q); else b.moveTo(q); }
  c->drawPath(b.detach(), p);
}
std::array<float, 25> overtonesOf(const std::string& name, int step) {
  float own[cn::kOwnOver];
  for (int h = 0; h < cn::kOwnOver; ++h) own[h] = 1.f / (float)std::pow(h + 1, 1.3);
  std::array<float, 25> o{};
  double e = 1e-9;
  for (int h = 1; h * step <= 24; ++h) { const double x = cn::overtone(cn::soundOf(name), h, 220. * step * h, .7, .15, own); o[(size_t)(h * step)] = (float)x; e += x * x; }
  for (float& x : o) x /= (float)std::sqrt(e);
  return o;
}
struct Strip { SkRect a, mid, b; float bar; };
Strip strip(const Room& G) {
  const float R = G.R + 25;
  return {SkRect::MakeLTRB(G.L, G.foot0 + 11, G.L + 50, G.foot1), SkRect::MakeLTRB(G.bar0(), G.foot0 - 2, G.bar1(), G.foot1 - 13), SkRect::MakeLTRB(R - 50, G.foot0 + 11, R, G.foot1), G.foot1 - 6};
}
void sounds(SkCanvas* c, const Room& G, const PicArgs& a) {
  V v{a.d, a.s};
  const float t = (float)clampd(v("blend", 0) / 100, 0, 1);
  const std::string A = v.text("snd", "warm"), B = v.text("snd2", "strings");
  const auto oa = overtonesOf(A, 1), ob = overtonesOf(B, 1 << (int)clampd(v("up2", 0), 0, 2));
  std::array<float, 25> m{};
  const double tilt = (v("bright", 50) - 50) / 50;
  for (int h = 1; h <= 24; ++h) m[(size_t)h] = (oa[(size_t)h] * (1 - t) + ob[(size_t)h] * t) * (float)std::pow(h, tilt * (tilt > 0 ? .7 : 1.6));
  auto name = [&](const char* k, const std::string& id) { const ChoiceDef* q = a.d.choice(k); if (q) for (const auto& o : q->opts) if (o.first == id) return o.second; return id; };
  const Strip S = strip(G);
  text(c, a, name("snd", A), S.a.left(), G.foot0 + 6, white(.45f + .5f * (1 - t)), 9, 0);
  text(c, a, name("snd2", B), S.b.right(), G.foot0 + 6, white(.45f + .5f * t), 9, 2);
  oneWave(c, S.a, oa, stroke(withAlpha(a.col, .35f + .65f * (1 - t)), 1.3f));
  oneWave(c, S.b, ob, stroke(withAlpha(kAmber, .35f + .65f * t), 1.3f));
  oneWave(c, S.mid, m, stroke(ui::flatRun(a.col, a.col), 1.6f));
  c->drawLine(S.mid.left(), S.bar, S.mid.right(), S.bar, stroke(white(.18f), 2));
  c->drawLine(S.mid.left(), S.bar, S.mid.left() + S.mid.width() * t, S.bar, stroke(a.col, 2));
}

// the gauge and its line (Faintest): under it false notes are left out
void gauge(SkCanvas* c, const Room& G, double floor) {
  const float x = Room::kGauge, y = G.levelY(floor);
  c->drawLine(x, G.levelY(100), x, G.levelY(0), stroke(white(.14f), 2));
  if (floor > 0) c->drawRect(SkRect::MakeLTRB(x - 7, y, x + 7, G.B - 1), fill(withAlpha(kAmber, .13f)));
  c->drawLine(x - 8, y, x + 8, y, stroke(withAlpha(kAmber, floor > 0 ? .95f : .5f), 1.6f));
}

// what the lines are, written at the example's first note; while sound passes, one line of words on top
void words(SkCanvas* c, const Room& G, const PicArgs& a, const Example& E) {
  const float x = G.L + (G.R - G.L) * (float)Example::kFrom[0] + 1;
  int up = 0, low = 0;
  for (int k = 0; k < E.harms; ++k) { up = std::max(up, E.harm[k]); low = std::min(low, E.harm[k]); }
  const double at = Example::kNote[0], play = at + 12 * E.oct;
  const bool shown = E.harms && E.hlev > 0, over = shown && low < 0;   // the harmony lies below: the words go over their lines
  auto line = [&](double p, bool top) { return G.y(p) + (top ? -7.f : 14.f); };
  const float w = text(c, a, "heard", x, line(at, over), white(kHeard), 9.5f, 0);
  text(c, a, "played", E.oct == 0 ? x + w + 8 : x, line(play, over), playedCol(a), 9.5f, 0);
  if (shown) text(c, a, "added", x, line(play + (over ? low : up), !over), kHarm, 9.5f, 0);
  if (E.sub > 0) text(c, a, "sub", G.R + 24, G.B - 8, kAmber, 9.5f, 2);
}
void key(SkCanvas* c, const Room& G, const PicArgs& a, const Example& E) {
  float x = G.L + 3;
  auto say = [&](const char* s, SkColor col) { x += text(c, a, s, x, G.T + 8, col, 9.5f, 0) + 9; };
  say("heard", white(kHeard));
  say("played", playedCol(a));
  if (E.harms && E.hlev > 0) say("added", kHarm);
}

void catchPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  Room G(z);
  V v{a.d, a.s};
  const Example E(a.d, a.s);
  c->drawRRect(cornered(SkRect::MakeLTRB(2, G.T - 4, G.R + 28, G.B + 2), 5), fill(white(.03f)));
  sounds(c, G, a);
  gauge(c, G, v("floor", 0));
  if (a.under) { key(c, G, a, E); return; }
  E.range(G);
  text(c, a, v.text("time", "live") == "clip" ? "no delay" : "20 ms delay", G.L + 3, G.T + 8, white(.6f), 9, 0);
  example(c, G, a, E, (float)clampd(v("mix", 100) / 100, 0, 1));
  words(c, G, a, E);
}

// ---- while sound passes
struct Flow {
  struct Bit { double t; float id[kSlots], heard[kSlots], play[kSlots], loud[kSlots], h1[kSlots], h2[kSlots]; };
  std::vector<Bit> v;                 // the oldest first
  double lo = 50, hi = 76, t = 0;
};
bool catchTold(const std::vector<float>& r) { return Said{r}.ok() && (r[0] > kQuiet || r[1] > kQuiet || r[2] > 0); }
double catchWaits(const DeviceDef&, const DeviceState&) { return kSpan; }

void catchMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Said said{a.heard->report};
  if (!said.ok()) return;
  if (!a.heard->kept) a.heard->kept = std::make_shared<Flow>();
  Flow& F = *std::static_pointer_cast<Flow>(a.heard->kept);
  const double now = a.heard->now, dt = std::max(0., now - F.t);
  F.t = now;
  if (F.v.empty() || now > F.v.back().t) {
    Flow::Bit b;
    b.t = now;
    for (int s = 0; s < kSlots; ++s) { b.id[s] = said.at(s, 0); b.heard[s] = said.at(s, 1); b.play[s] = said.at(s, 2); b.loud[s] = said.at(s, 3); b.h1[s] = said.at(s, 4); b.h2[s] = said.at(s, 5); }
    F.v.push_back(b);
  }
  size_t old = 0;
  while (old + 1 < F.v.size() && F.v[old + 1].t < now - kSpan) ++old;
  F.v.erase(F.v.begin(), F.v.begin() + (long)old);
  Room G(z);
  double lo = 1e9, hi = -1e9;
  for (const auto& b : F.v) for (int s = 0; s < kSlots; ++s) if (b.id[s] > 0) for (float p : {b.heard[s], b.play[s], b.h1[s], b.h2[s]}) if (p > 0) { lo = std::min(lo, (double)p); hi = std::max(hi, (double)p); }
  if (hi > lo - 1 && hi > 0) {
    G.fit(lo, hi);
    const double e = 1 - std::exp(-dt * 9);
    F.lo += (G.lo - F.lo) * e;
    F.hi += (G.hi - F.hi) * e;
  }
  G.lo = F.lo;
  G.hi = F.hi;
  SkAutoCanvasRestore back(c, true);
  c->save();
  c->clipRect(SkRect::MakeLTRB(G.L - 3, G.T - 4, G.R + 28, G.B + 2));
  auto X = [&](double t) { return G.R - (G.R - G.L) * (float)((now - t) / kSpan); };
  auto lines = [&](auto&& pitch, SkColor col, double scale) {
    for (int s = 0; s < kSlots; ++s) {
      Ribbon r;
      float id = 0;
      for (const auto& b : F.v) {
        const float p = b.id[s] > 0 ? pitch(b, s) : 0;
        if (b.id[s] != id || p <= 0) { r.draw(c, col); r = Ribbon{}; id = b.id[s]; }
        if (p > 0) r.add(X(b.t), G.y(p), scale > 0 ? scale * loudWidth(b.loud[s]) : kThin);
      }
      r.draw(c, col);
    }
  };
  V v{a.d, a.s};
  const float mix = (float)clampd(v("mix", 100) / 100, 0, 1), hl = (float)clampd(v("hlev", 70) / 100, 0, 1);
  lines([](const Flow::Bit& b, int s) { return b.h1[s]; }, withAlpha(kHarm, .3f + .6f * mix), .3 + .7 * hl);
  lines([](const Flow::Bit& b, int s) { return b.h2[s]; }, withAlpha(kHarm, .3f + .6f * mix), .3 + .7 * hl);
  lines([](const Flow::Bit& b, int s) { return b.play[s]; }, withAlpha(playedCol(a), .35f + .65f * mix), 1);
  lines([](const Flow::Bit& b, int s) { return b.heard[s]; }, white(kHeard), 0);
  c->restore();
  for (int s = 0; s < kSlots; ++s) if (said.at(s, 0) > 0) {  // each note that is heard, on the gauge: grey under the line
    const double lv = (20 * std::log10(std::max(1e-5f, said.at(s, 3))) + 60) * 2;
    c->drawCircle(Room::kGauge, G.levelY(lv), 3, fill(said.at(s, 2) > 0 ? playedCol(a) : white(.45f)));
  }
  // the notes that sound now, by name; two that would cover each other: the louder one
  struct Tag { float y, loud; double p; SkColor c; };
  std::vector<Tag> tags;
  int sounding = 0;
  for (int s = 0; s < kSlots; ++s) if (said.at(s, 0) > 0) {
    ++sounding;
    if (said.at(s, 2) > 0) tags.push_back({G.y(said.at(s, 2)), said.at(s, 3) + 1, (double)said.at(s, 2), playedCol(a)});
    for (int k = 4; k < 6; ++k) if (said.at(s, k) > 0 && hl > 0) tags.push_back({G.y(said.at(s, k)), said.at(s, 3), (double)said.at(s, k), kHarm});
  }
  std::sort(tags.begin(), tags.end(), [](const Tag& p, const Tag& q) { return p.loud > q.loud; });
  std::vector<float> taken;
  for (const Tag& g : tags) {
    if (std::any_of(taken.begin(), taken.end(), [&](float y) { return std::fabs(y - g.y) < 9; })) continue;
    taken.push_back(g.y);
    text(c, a, noteName(g.p), G.R + 5, g.y + 3.2f, g.c, 9.5f, 0, true);
  }
  text(c, a, sounding == 1 ? "1 note" : fmt("%d notes", sounding), G.R - 2, G.B - 3, white(.8f), 9, 2);
}

void catchHandles(const DeviceDef& d, const DeviceState& st, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  Room G(z);
  const Example E(d, st);
  E.range(G);
  V v{d, st};
  const float W = G.R - G.L;
  auto X = [&](double u) { return G.L + W * (float)u; };
  auto U = [G, W](float x) { return (double)((x - G.L) / W); };
  using Ex = Example;
  const double up = 12 * E.oct;
  o.push_back(handle("oct", X(.5), G.y(Ex::kNote[1] + up + E.heard(1, .5) * E.bends), kTone, fmt("Octave %+d", (int)E.oct), {"oct"},
                     [G](DeviceState& s, SkPoint p, SkPoint) { s.v["oct"] = clampd(std::lround((G.pitch(p.y()) - Ex::kNote[1]) / 12), -3, 3); }));
  o.push_back(handle("attack", X(E.rampEnd(0)), G.y(Ex::kNote[0] + up), SK_ColorWHITE, "Attack " + msText(E.attack / 1000), {"attack"},
                     [U](DeviceState& s, SkPoint p, SkPoint) { s.v["attack"] = Ex::back((U(p.x()) - Ex::kFrom[0]) / ((Ex::kTo[0] - Ex::kFrom[0]) * .92), 1, 2000); }));
  if (!E.hold)
    o.push_back(handle("release", X(E.tailEnd(2)), G.y(Ex::kNote[2] + up), SK_ColorWHITE, "Release " + msText(E.release / 1000), {"release"},
                       [U](DeviceState& s, SkPoint p, SkPoint) { s.v["release"] = Ex::back((U(p.x()) - Ex::kTo[2]) / (1 - Ex::kTo[2]), 20, 10000); }));
  o.push_back(handle("glide", X(E.slideEnd(2)), G.y(Ex::kNote[2] + up) - 11, kAmber, "Glide " + msText(E.glide / 1000), {"glide"},
                     [U](DeviceState& s, SkPoint p, SkPoint) { s.v["glide"] = Ex::back((U(p.x()) - Ex::kFrom[2]) / ((Ex::kTo[2] - Ex::kFrom[2]) * .9), 0, 1000); }));
  o.push_back(handle("floor", Room::kGauge + 7, G.levelY(v("floor", 0)), kAmber, "Faintest " + pct(v("floor", 0)), {"floor"},
                     [G](DeviceState& s, SkPoint p, SkPoint) { s.v["floor"] = std::round(G.levelAt(p.y())); }));
  const Strip S = strip(G);
  PicHandle b = handle("blend", S.mid.left() + S.mid.width() * (float)clampd(v("blend", 0) / 100, 0, 1), S.bar, SK_ColorWHITE, "A to B " + pct(v("blend", 0)), {"blend"},
                       [S](DeviceState& s, SkPoint p, SkPoint) { s.v["blend"] = 100 * clampd((p.x() - S.mid.left()) / S.mid.width(), 0, 1); });
  b.look = PicHandle::Thumb;
  o.push_back(b);
}
bool catchTap(const DeviceDef&, DeviceState&, SkSize z, SkPoint p, std::vector<std::string>& keys) {  // a click on a sound: its list
  const Strip S = strip(Room(z));
  if (p.y() < S.a.top() - 16) return false;
  if (p.x() < S.a.right() + 4) { keys.push_back("menu:snd"); return true; }
  if (p.x() > S.b.left() - 4) { keys.push_back("menu:snd2"); return true; }
  return false;
}
}  // namespace

void catchPics(std::map<std::string, InstPic>& o) {
  InstPic p{300, catchPaint, catchHandles};
  p.tap = catchTap;
  p.move = catchMove;
  p.told = catchTold;
  p.waits = catchWaits;
  o["catch"] = p;
}
}  // namespace fn::dev
