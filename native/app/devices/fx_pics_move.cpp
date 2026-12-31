// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Move's picture (Ilja's pick, 28 Dec 2026: "dot in a field", then "sleek and flat, no glowing, easier to see some of
// the gradients, some numbers"). Up and down is pitch on a real scale, left to right is where you hear it. The coloured part is what
// the filter lets through, in six flat steps from blue (low) to violet (high). One colour for each thing that moves:
//   violet  the filter's edge, as thick as Resonance       pink    the phaser's three gaps, at the pitches where they are
//   teal    how much of the width it uses, and where now   amber   the ring: full level; the dot in it shrinks with the level
//   orange  the dot's rim: Warmth                          white   the way it can go, and where it has just been
// Under the field: what moves it, over time. Everything stands where the engine's own rule puts it (engine/core/move_plan.h).
#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>

#include "../../engine/core/move_plan.h"
#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
namespace mv = al::move;
constexpr SkColor kFilter = 0xffc4adff, kGap = 0xffff7eb0, kSides = 0xff3fd0c0, kWarmth = 0xffff8a3c;  // colour: one per thing that moves, on the pictures' dark ground
constexpr double kLow = 40, kHigh = 18000;
constexpr struct { double from; SkColor col; } kStepsOf[6] = {{40, 0xff26407e}, {160, 0xff33489a}, {500, 0xff4a4cb4}, {1500, 0xff6550c4}, {4500, 0xff8255cf}, {11000, 0xffa05cd6}};  // colour: one per thing that moves, on the pictures' dark ground
constexpr const char* kStep[8] = {"s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8"};

struct Field {
  float L = 32, R, T = 22, B, y0, y1;  // y0, y1: the strip under it
  int drv;
  double note, swing, edge, pat[8], fil, pha, pan, vol, freq, res, warm;
  bool opp;
  Field(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    R = z.width() - 8; y1 = z.height() - 6; y0 = y1 - 34; B = y0 - 20;
    drv = mv::driverOf(v.text("drv", "wave"));
    note = mv::noteBeats(v.text("rate", "1/4"));
    swing = clampd(v("swing"), 0, 100) / 300; edge = clampd(v("edge", 70) / 100, 0, 1);
    for (int i = 0; i < 8; ++i) pat[i] = clampd(v(kStep[i], mv::kSteps[i]) / 100, 0, 1);
    fil = clampd(v("fil", 55) / 100, 0, 1); pha = clampd(v("pha") / 100, 0, 1); pan = clampd(v("pan", 35) / 100, 0, 1); vol = clampd(v("vol") / 100, 0, 1);
    freq = clampd(v("freq", 1300), 80, 12500); res = clampd(v("res", 30) / 100, 0, 1); warm = clampd(v("warm", 20) / 100, 0, 1);
    const std::string o = v.text("opp", "");
    opp = o == "1" || o == "true" || v("opp") > 0;
  }
  float mid() const { return (L + R) / 2; }
  float y(double f) const { return B - (B - T) * (float)(std::log(clampd(f, kLow, kHigh) / kLow) / std::log(kHigh / kLow)); }
  double hz(float py) const { return kLow * std::pow(kHigh / kLow, clampd((B - py) / (B - T), 0, 1)); }
  float x(double side) const { return mid() + (float)side * (R - L) * .45f; }
  double cut(double m) const { return clampd(freq * std::exp2(fil * 3 * m), 20, 20000); }
  SkPoint at(double m, int ear = 1) const { return {x(m * pan), y(cut(ear * m))}; }  // the dot when the mover is at m
  bool filters() const { return fil > .01; }
  bool byBeat() const { return drv == mv::Wave || drv == mv::Steps || drv == mv::Chance; }
  double span() const { return clampd(note * (drv == mv::Wave ? 4 : 8), 2, 16); }  // beats in the strip
  double goal(double beat) const { return mv::goal(drv, beat, note, swing, edge, pat); }
  int columns() const { return (int)std::lround(span() / note); }
};

struct Trail {  // what was: the mover, the sound, and when
  struct At { double t, m, in, beat; };
  std::deque<At> v;
  double top = 1e-3;
};

void axes(SkCanvas* c, const PicArgs& a, const Field& F) {
  text(c, a, "What you hear is coloured, high sounds are up", F.L, 14, white(.75f), 9.5f);
  for (auto& [f, name] : {std::pair<double, const char*>{100, "100"}, {1000, "1k"}, {10000, "10k"}}) text(c, a, name, F.L - 5, F.y(f) + 3, num::kQuietInk, 9, 2);
  text(c, a, "Left", F.L, F.B + 14, num::kQuietInk, 9);
  text(c, a, "Right", F.R, F.B + 14, num::kQuietInk, 9, 2);
}

// the strip while Wave, Steps or Chance move it: the engine's rule over the next beats, so it stands still
void rule(SkCanvas* c, const PicArgs& a, const Field& F, double from) {
  const double n = F.span();
  c->drawRect(SkRect::MakeLTRB(F.L, F.y0, F.R, F.y1), fill(num::well()));
  if (F.drv == mv::Steps) {
    const float w = (F.R - F.L) / F.columns();
    for (int i = 0; i < F.columns(); ++i) {
      const long long st = std::llround(from / F.note) + i;
      const float h = 2 + (F.y1 - F.y0 - 2) * (float)F.pat[((st % 8) + 8) % 8];
      c->drawRect(SkRect::MakeLTRB(F.L + i * w + 1, F.y1 - h, F.L + (i + 1) * w - 1, F.y1), fill(white(.2f)));
    }
  }
  for (int b = 1; b < n; ++b) vline(c, F.L + (F.R - F.L) * (float)(b / n), F.y0, F.y1, stroke(white(b % 4 ? .07f : .2f), 1));
  if (F.byBeat()) {
    SkPathBuilder b;
    // the glide the engine gives it (Edge), so that the line is what is heard
    const double tau = F.drv == mv::Wave ? .0015 : (1.5 + F.edge * F.edge * 90) * .001, step = n / (F.R - F.L), k = 1 - std::exp(-step * beatSecs() / tau);
    double m = F.goal(from - .5 * F.note);
    for (double q = from - F.note; q < from; q += step) m += (F.goal(q) - m) * k;
    for (float x = F.L; x <= F.R; x += 1) {
      m += (F.goal(from + (x - F.L) * step) - m) * k;
      const float y = (F.y0 + F.y1) / 2 - (float)m * ((F.y1 - F.y0) / 2 - 3);
      if (x == F.L) b.moveTo(x, y); else b.lineTo(x, y);
    }
    c->drawPath(b.detach(), stroke(white(.9f), 1.6f));
    const DeviceState& s = a.s;
    const auto r = s.s.find("rate");
    if (const ChoiceDef* q = a.d.choice("rate"); q && r != s.s.end())
      for (auto& o : q->opts) if (o.first == r->second) text(c, a, o.second.size() > 6 ? r->second : o.second, F.L - 4, (F.y0 + F.y1) / 2 + 3, num::kQuietInk, 8.5f, 2);
  }
}

// the field with the mover at m; loud: 0 to 1, how bright what is heard stands
void field(SkCanvas* c, const PicArgs& a, const Field& F, double m, double loud, const Trail* was) {
  SkAutoCanvasRestore back(c, true);
  const SkRect box = SkRect::MakeLTRB(F.L, F.T, F.R, F.B);
  c->save();
  c->clipRect(box);
  c->drawRect(box, fill(num::well()));
  struct Ear { float x0, x1; double m; const char* name; };
  const std::vector<Ear> ears = F.opp ? std::vector<Ear>{{F.L, F.mid(), m, "L "}, {F.mid(), F.R, -m, "R "}} : std::vector<Ear>{{F.L, F.R, m, ""}};
  for (const Ear& e : ears) {
    const float top = F.filters() ? F.y(F.cut(e.m)) : F.T;
    for (int i = 0; i < 6; ++i) {
      const float y0 = std::max(top, i < 5 ? F.y(kStepsOf[i + 1].from) : F.T), y1 = F.y(kStepsOf[i].from);
      if (y1 > y0) c->drawRect(SkRect::MakeLTRB(e.x0, y0, e.x1, y1), fill(withAlpha(kStepsOf[i].col, .55f + .45f * (float)std::sqrt(loud))));
    }
    if (F.filters()) c->drawRect(SkRect::MakeLTRB(e.x0, top - 1 - 5 * (float)F.res, e.x1, top + 1 + 5 * (float)F.res), fill(kFilter));
    if (F.pha > .01) for (double k : mv::kGaps) {
      const float y = F.y(mv::gapHz(F.pha, e.m) * k), al = (float)std::min(1., F.pha * 4);
      c->drawRect(SkRect::MakeLTRB(e.x0, y - 4, e.x1, y + 4), fill(withAlpha(num::well(), al)));
      for (float q : {-5.f, 4.f}) c->drawRect(SkRect::MakeLTRB(e.x0, y + q, e.x1, y + q + 1.3f), fill(withAlpha(kGap, al)));
    }
  }
  for (double f : {100., 1000., 10000.}) hline(c, F.y(f), F.L, F.R, stroke(white(.08f), 1));
  vline(c, F.mid(), F.T, F.B, stroke(white(.14f), 1));
  for (int ear : F.opp ? std::vector<int>{1, -1} : std::vector<int>{1}) {
    SkPathBuilder way;
    for (int i = 0; i <= 20; ++i) { const SkPoint p = F.at(i / 10. - 1, ear); if (i) way.lineTo(p); else way.moveTo(p); }
    c->drawPath(way.detach(), stroke(white(.45f), 1.1f, true, 2, 4));
    for (double e : {-1., 1.}) { const SkPoint p = F.at(e, ear); c->drawCircle(p, 2.3f, fill(white(.7f))); }
    if (was) for (size_t i = 0; i < was->v.size(); ++i) {
      const float age = (float)clampd((a.heard->now - was->v[i].t) / .7, 0, 1);
      if (age < 1) c->drawCircle(F.at(was->v[i].m, ear), 1.2f + 2 * (1 - age), fill(white(.55f * (1 - age))));
    }
    const SkPoint p = F.at(m, ear);
    const float full = F.opp ? 8 : 10, r = std::max(2.f, full * (float)(1 - F.vol * (1 - m) * .5));
    if (F.vol > .01) c->drawCircle(p, full + 2, stroke(num::kLevel, 1.4f));
    c->drawCircle(p, r, fill(SK_ColorWHITE));
    if (F.warm > .01) { const float w = std::min(r * .7f, 6 * (float)F.warm); c->drawCircle(p, r - w / 2, stroke(kWarmth, w)); }
    if (F.opp && r > 5) text(c, a, ear > 0 ? "L" : "R", p.x(), p.y() + 3.2f, SK_ColorBLACK, 9, 1, true);
  }
  const SkPoint dot = F.at(m);
  if (F.pha > .01) for (double k : mv::kGaps) { const double f = mv::gapHz(F.pha, m) * k; num::chip(c, a, num::hz(f), F.R - 2, (float)clampd(F.y(f), F.T + 8, F.B - 8), kGap, 2); }
  if (F.filters()) for (const Ear& e : ears) {
    const float y = (float)clampd(F.y(F.cut(e.m)), F.T + 8, F.B - 8);
    const bool right = e.name[0] != 'R' && dot.x() < F.L + 75;
    num::chip(c, a, e.name + num::hz(F.cut(e.m)), right ? F.mid() - 2 : e.x0 + 3, y, kFilter, right ? 2 : 0);
  }
  if (F.vol > .01) {
    const bool left = dot.x() > F.R - 75;
    num::chip(c, a, num::db(20 * std::log10(std::max(1e-3, 1 - F.vol * (1 - m) * .5))), dot.x() + (left ? -15 : 15), (float)clampd(dot.y() + 17, F.T + 8, F.B - 8), num::kLevel, left ? 2 : 0);
  }
  c->restore();
  // teal: how much of the width it uses, and where it is
  c->drawRect(SkRect::MakeLTRB(F.L, F.B + 2, F.R, F.B + 4), fill(white(.1f)));
  if (F.pan > .01) c->drawRect(SkRect::MakeLTRB(F.x(-F.pan), F.B + 2, F.x(F.pan), F.B + 4), fill(kSides));
  c->drawRect(SkRect::MakeXYWH(F.x(m * F.pan) - 1.5f, F.B, 3, 6), fill(kSides));
  if (F.pan > .01) {
    const int v = (int)std::lround(std::fabs(m) * F.pan * 100);
    text(c, a, v < 1 ? std::string("Middle") : fmt("%d %% ", v) + (m < 0 ? "left" : "right"), F.mid(), F.B + 15, kSides, 9.5f, 1);
  }
}

void movePaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Field F(a.d, a.s, z);
  axes(c, a, F);
  if (a.under) return;
  rule(c, a, F, 0);
  if (!F.byBeat()) text(c, a, F.drv == mv::Hits ? "Every hit throws it to the other end" : "Loud pushes it up, quiet lets it fall", F.mid(), (F.y0 + F.y1) / 2 + 3, white(.5f), 9.5f, 1);
  field(c, a, F, F.byBeat() ? .55 : 1, .5, nullptr);
}

bool moveTold(const std::vector<float>& r) { return r.size() >= 4 && (r[1] > kQuiet || r[2] > kQuiet); }

void moveMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  if (a.heard->report.size() < 4) return;
  const Field F(a.d, a.s, z);
  if (!a.heard->kept) a.heard->kept = std::make_shared<Trail>();
  Trail& K = *std::static_pointer_cast<Trail>(a.heard->kept);
  const double now = a.heard->now, m = clampd(a.heard->rep(0), -1, 1), in = a.heard->rep(2), beat = a.heard->rep(3);
  if (K.v.empty() || now > K.v.back().t) K.v.push_back({now, m, in, beat});
  while (K.v.size() > 1 && K.v.front().t < now - 4) K.v.pop_front();
  K.top = std::max({1e-3, K.top * .997, in});
  const double n = F.span(), from = std::floor(beat / n + 1e-6) * n;
  rule(c, a, F, from);
  const float h = F.y1 - F.y0, w = F.R - F.L;
  if (F.byBeat()) {
    const float x = F.L + w * (float)((beat - from) / n);
    if (F.drv == mv::Steps) {
      const float cw = w / F.columns();
      const int i = std::clamp((int)(mv::at(beat, F.note, F.swing).step - std::llround(from / F.note)), 0, F.columns() - 1);
      const float top = 2 + (h - 2) * (float)F.pat[((mv::at(beat, F.note, F.swing).step % 8) + 8) % 8];
      c->drawRect(SkRect::MakeLTRB(F.L + i * cw + 1, F.y1 - top, F.L + (i + 1) * cw - 1, F.y1), fill(white(.25f)));
    }
    c->drawCircle(x, (F.y0 + F.y1) / 2 - (float)m * (h / 2 - 3), 3.5f, fill(SK_ColorWHITE));
  } else {  // the last four seconds: the sound in grey, the mover over it
    SkPathBuilder b;
    for (size_t i = 0; i < K.v.size(); ++i) {
      const float x = F.R - w * (float)((now - K.v[i].t) / 4), y = (F.y0 + F.y1) / 2 - (float)K.v[i].m * (h / 2 - 3);
      if (x < F.L) continue;
      c->drawRect(SkRect::MakeLTRB(x - 1.2f, F.y1 - h * (float)std::sqrt(K.v[i].in / K.top), x + 1.2f, F.y1), fill(white(.22f)));
      if (b.isEmpty()) b.moveTo(x, y); else b.lineTo(x, y);
    }
    c->drawPath(b.detach(), stroke(white(.9f), 1.6f));
    c->drawCircle(F.R - 3, (F.y0 + F.y1) / 2 - (float)m * (h / 2 - 3), 3.5f, fill(SK_ColorWHITE));
  }
  field(c, a, F, m, clampd(a.heard->rep(1) / K.top, 0, 1), &K);
}

void moveHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Field F(d, s, z);
  const SkPoint end = F.at(1);
  o.push_back(handle("end", end.x(), end.y(), kFilter, fmt("Filter %.0f %%, Sides %.0f %%", F.fil * 100, F.pan * 100), {"fil", "pan"}, [F](DeviceState& s, SkPoint p, SkPoint) {
    s.v["pan"] = clampd(std::fabs(p.x() - F.mid()) / ((F.R - F.L) * .45f) * 100, 0, 100);
    s.v["fil"] = clampd(std::log2(F.hz(p.y()) / F.freq) / 3 * 100, 0, 100);
  }));
  o.push_back(handle("freq", F.x(0), F.y(F.freq), num::kPitch, "Frequency " + num::hz(F.freq), {"freq"}, [F](DeviceState& s, SkPoint p, SkPoint) { s.v["freq"] = clampd(F.hz(p.y()), 80, 12500); }));
  if (F.drv != mv::Steps) return;
  const float w = (F.R - F.L) / F.columns();
  for (int i = 0; i < 8 && i < F.columns(); ++i) {
    PicHandle h = handle(kStep[i], F.L + (i + .5f) * w, F.y1 - 2 - (F.y1 - F.y0 - 2) * (float)F.pat[i], SK_ColorWHITE, fmt("Step %d: %.0f %%", i + 1, F.pat[i] * 100), {kStep[i]},
                         [F, i](DeviceState& s, SkPoint p, SkPoint) { s.v[kStep[i]] = clampd((F.y1 - p.y()) / (F.y1 - F.y0 - 2) * 100, 0, 100); });
    h.look = PicHandle::Box;
    h.box = SkRect::MakeLTRB(F.L + i * w, F.y0, F.L + (i + 1) * w, F.y1);
    o.push_back(h);
  }
}
}  // namespace

void moverPics(std::map<std::string, InstPic>& o) {
  InstPic p{320, movePaint, moveHandles};
  p.told = moveTold;
  p.move = moveMove;
  o["move"] = p;
}
}  // namespace fn::dev
