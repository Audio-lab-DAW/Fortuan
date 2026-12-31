// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Distort's picture (Ilja's pick, 28 Dec 2026: "before and after", flat, with numbers). Grey is the sound that goes in,
// the colour is what comes out, over the last two seconds. The more the curve bends it, the further its colour goes, in six steps
// from brown to yellow. Amber hangs down from the top as far as Squash holds the sound back, violet under it as far as Soft highs
// holds down what the bending adds on top. At rest the same is worked out for four
// hits with the engine's own numbers (engine/core/heat_curves.h).
#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>

#include "../../engine/core/heat_curves.h"
#include "devices/num_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
namespace ht = al::heat;
constexpr SkColor kBent[6] = {0xff7a4630, 0xffa5532d, 0xffcf6a2c, 0xfff08a36, 0xffffb14a, 0xffffe08a};  // colour: how much is bent, step by step, on the pictures' dark ground
constexpr double kSecs = 2;

struct Bar { double t = 0, in = 0, out = 0, held = 0, bent = 0, soft = 0; };  // in, out: peaks; held, soft: dB; bent: 0 to 1

struct Frame {
  float L = 30, R, T = 22, G = 22, T2 = 47, M, H;  // G: the height of the two strips, T2: where the violet one starts; M, H: the middle and half the height of the wave
  double squash, heat, mix, soft;
  int metal;
  Frame(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    R = z.width() - 8;
    const float top = T2 + G + 5, foot = z.height() - 32;
    M = (top + foot) / 2; H = (foot - top) / 2;
    squash = clampd(v("squash", 20) / 100, 0, 1); heat = clampd(v("heat", 40) / 100, 0, 1); mix = clampd(v("mix", 100) / 100, 0, 1); soft = clampd(v("soft", 60) / 100, 0, 1);
    metal = ht::metalOf(v.text("metal", "clay"));
  }
  float high(double lin) const { return H * (float)std::pow(clampd(lin, 0, 1), .6); }
  // how much of a peak that goes `drive` deep into the curve the curve takes away
  double bent(double drive) const {
    if (heat <= 0 || drive <= 1e-6) return 0;
    const ht::Metal& m = ht::metal(metal);
    const double f0 = al::sat::fN(m.curve, m.bias), slope = (al::sat::fN(m.curve, m.bias + 1e-4) - al::sat::fN(m.curve, m.bias - 1e-4)) / 2e-4;
    const double y = std::max(std::fabs(al::sat::fN(m.curve, m.bias + drive) - f0), std::fabs(al::sat::fN(m.curve, m.bias - drive) - f0));
    return clampd(1 - y / (drive * slope), 0, 1) * mix;
  }
};

void bars(SkCanvas* c, const Frame& F, const std::vector<Bar>& v, double now, float w) {
  for (const Bar& b : v) {
    const float x = F.R - (F.R - F.L) * (float)((now - b.t) / kSecs), l = std::max(F.L, x - w / 2), r = std::min(F.R, x + w / 2 - .5f);
    if (r <= l) continue;
    const float a = F.high(b.in), o = F.high(b.out);
    if (a > .4f) c->drawRect(SkRect::MakeLTRB(l, F.M - a, r, F.M + a), fill(white(.32f)));
    if (o > .4f) c->drawRect(SkRect::MakeLTRB(l, F.M - o, r, F.M + o), fill(kBent[std::min(5, (int)(b.bent * 6))]));
    if (a > o + .5f) for (float y : {F.M - a, F.M + a - 1}) c->drawRect(SkRect::MakeLTRB(l, y, r, y + 1), fill(white(.55f)));
    if (b.held > .2) c->drawRect(SkRect::MakeLTRB(l, F.T, r + .5f, F.T + std::min(F.G, (float)b.held / 30 * F.G)), fill(num::kLevel));
    if (b.soft > .2) c->drawRect(SkRect::MakeLTRB(l, F.T2, r + .5f, F.T2 + std::min(F.G, (float)b.soft / 18 * F.G)), fill(num::kPitch));
  }
}
void numbers(SkCanvas* c, const PicArgs& a, const Frame& F, const Bar& b, SkSize z) {
  const float w = (F.R - F.L) / 5, y = z.height() - 7;
  num::cell(c, a, "In", num::db(dbOf(b.in)), F.L + w * .5f, y, white(.8f));
  num::cell(c, a, "Held back", fmt("%.0f dB", b.held), F.L + w * 1.5f, y, num::kLevel);
  num::cell(c, a, "Bent", fmt("%.0f %%", b.bent * 100), F.L + w * 2.5f, y, a.col);
  num::cell(c, a, "Highs", b.soft < .5 ? "0 dB" : fmt("\xE2\x88\x92%.0f dB", b.soft), F.L + w * 3.5f, y, num::kPitch);
  num::cell(c, a, "Out", num::db(dbOf(b.out)), F.L + w * 4.5f, y, SK_ColorWHITE);
}

// four hits as the settings would leave them
std::vector<Bar> example(const Frame& F, const DeviceState& s) {
  std::vector<Bar> v;
  const auto rel = s.s.find("rel");
  const double drive = ht::driveOf(F.heat), fall = std::exp(-kSecs / 100 / (rel != s.s.end() && rel->second == "slow" ? .7 : .14));
  const ht::Metal& m = ht::metal(F.metal);
  const double make = ht::level(m.curve, drive, F.heat > 0 ? m.bias : 0, F.squash);
  double env = 0;
  for (int i = 0; i < 100; ++i) {
    const double t = i * kSecs / 100, u = std::fmod(t, .5), in = (std::fmod(t, 1.) < .5 ? .8 : .45) * std::exp(-u * 7) + .02;
    env = std::max(in, env * fall);
    Bar b;
    b.t = t; b.in = in; b.held = F.squash > 0 ? -ht::squashDb(dbOf(env), F.squash) : 0;
    const double x = in * ht::db2g(-b.held);
    b.bent = F.bent(x * drive);
    const double wet = make * (drive > 0 ? std::fabs(al::sat::fN(m.curve, x * drive + m.bias) - al::sat::fN(m.curve, m.bias)) : x);
    // the highs: small, so the curve only makes them louder, by its slope where the wave stands; the bending adds its own
    const double up = make * ht::db2g(-b.held) * (drive > 0 ? drive * (al::sat::fN(m.curve, x * drive * .5 + m.bias + 1e-4) - al::sat::fN(m.curve, x * drive * .5 + m.bias - 1e-4)) / 2e-4 : 1);
    b.soft = F.soft > 0 ? std::clamp(dbOf(up + b.bent * .8) - 10 * std::log10(ht::softAllow(F.soft)), 0., 18.) * std::min(1., F.soft * 10) : 0;
    b.out = std::min(1., in + (wet - in) * F.mix);
    v.push_back(b);
  }
  return v;
}

void heatPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Frame F(a.d, a.s, z);
  text(c, a, "Grey is your sound, the colour is what it becomes", F.L, 14, white(.75f), 9.5f);
  for (float t : {F.T, F.T2}) c->drawRect(SkRect::MakeLTRB(F.L, t, F.R, t + F.G), fill(num::well()));
  c->drawRect(SkRect::MakeLTRB(F.L, F.M - F.H, F.R, F.M + F.H), fill(num::well()));
  text(c, a, "Held", F.L - 4, F.T + 9, num::kLevel, 8.5f, 2);
  text(c, a, "Highs", F.L - 4, F.T2 + 9, num::kPitch, 8.5f, 2);
  for (int d : {6, 12, 24}) {
    const float y = F.high(std::pow(10., -d / 20.));
    for (float q : {F.M - y, F.M + y}) hline(c, q, F.L, F.R, stroke(white(.08f), 1));
    text(c, a, fmt("\xE2\x88\x92%d", d), F.L - 4, F.M - y + 3, num::kQuietInk, 8.5f, 2);
  }
  if (a.under) return;
  const std::vector<Bar> v = example(F, a.s);
  bars(c, F, v, kSecs, (F.R - F.L) / 100);
  numbers(c, a, F, v[50], z);
}

bool heatTold(const std::vector<float>& r) { return r.size() >= 4 && (r[0] > kQuiet || r[1] > kQuiet); }

struct Kept { std::vector<Bar> v; Bar show; };
void heatMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  if (a.heard->report.size() < 4) return;
  const Frame F(a.d, a.s, z);
  if (!a.heard->kept) a.heard->kept = std::make_shared<Kept>();
  Kept& K = *std::static_pointer_cast<Kept>(a.heard->kept);
  const double now = a.heard->now, last = K.v.empty() ? now - .033 : K.v.back().t;
  if (K.v.empty() || now > last)
    K.v.push_back({now, a.heard->rep(0), a.heard->rep(1), std::max(0., -dbOf(std::max(1e-4, 1 - a.heard->rep(2)))), F.bent(a.heard->rep(3)), a.heard->report.size() > 4 ? std::max(0., -dbOf(std::max(1e-3, 1 - a.heard->rep(4)))) : 0});
  size_t old = 0;
  while (old < K.v.size() && K.v[old].t < now - kSecs - .1) ++old;
  K.v.erase(K.v.begin(), K.v.begin() + (long)old);
  bars(c, F, K.v, now, (F.R - F.L) * (float)(std::clamp(now - last, .012, .06) / kSecs) + .5f);
  const Bar& b = K.v.back();  // the numbers fall slowly, or nobody could read them
  const double k = std::exp(-(now - last) * 2.5);
  K.show = {now, std::max(b.in, K.show.in * k), std::max(b.out, K.show.out * k), std::max(b.held, K.show.held * k), std::max(b.bent, K.show.bent * k), std::max(b.soft, K.show.soft * k)};
  numbers(c, a, F, K.show, z);
}

void heatHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Frame F(d, s, z);
  PicHandle q = handle("squash", F.L + 9, F.T + 3 + (F.G - 6) * (float)F.squash, num::kLevel, "Squash " + pct(F.squash * 100), {"squash"},
                       [F](DeviceState& s, SkPoint p, SkPoint) { s.v["squash"] = clampd((p.y() - F.T - 3) / (F.G - 6) * 100, 0, 100); });
  o.push_back(q);
  o.push_back(handle("soft", F.L + 9, F.T2 + 3 + (F.G - 6) * (float)F.soft, num::kPitch, "Soft highs " + pct(F.soft * 100), {"soft"},
                     [F](DeviceState& s, SkPoint p, SkPoint) { s.v["soft"] = clampd((p.y() - F.T2 - 3) / (F.G - 6) * 100, 0, 100); }));
  const float x = F.R - 9;
  o.push_back(handle("heat", x, F.M + F.H - 8 - (2 * F.H - 16) * (float)F.heat, kBent[std::min(5, (int)(F.heat * 6))], "Heat " + pct(F.heat * 100), {"heat"},
                     [F](DeviceState& s, SkPoint p, SkPoint) { s.v["heat"] = clampd((F.M + F.H - 8 - p.y()) / (2 * F.H - 16) * 100, 0, 100); }));
}
}  // namespace

void heatPics(std::map<std::string, InstPic>& o) {
  InstPic p{310, heatPaint, heatHandles};
  p.told = heatTold;
  p.move = heatMove;
  o["heat"] = p;
}
}  // namespace fn::dev
