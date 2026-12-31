// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the plate reverb's picture (Hall with Type Plate; Ilja, 28 Dec 2026: "each function should have its own shape
// on the visual part ... you can understand how the sound would sound just by looking at it"). It is the sheet itself, seen from
// the front, with the wave one hit makes in it: left to right is time, front to back low to high notes, the height is how loud.
// Nothing swings for show: every point stands where the engine's own numbers (engine/core/dev_hall.h) put it, and it moves only
// with the sound. The surface is lit (height field, light from the slope).
//   Sheet       its colour, how long its highs last, and how far they run ahead of the lows: the crests lean (steel: not at all)
//   Swell       the wave starts flat and rises along the sheet before it falls
//   Step aside  the amber line: how far the wave runs while something plays
//   Decay       how far the wave runs along the sheet        Pre-delay   the still part before it starts
//   Damping     the back (highs) goes flat sooner            Low cut     the front (lows) lies flat
//   Size        how far apart the crests stand               Diffusion   sharp single crests, or one that swells together
//   Modulation  crests bend like a snake, Mod rate how often Shimmer     violet teeth that climb to the back
//   Duck        the hit presses a dent into the sheet        Width       how far apart the two pickups stand
//   Mix         the post (the sound itself) against the wave Output      how high all of it stands
//   Freeze      the wave runs on to the end as high as it began
#include <algorithm>
#include <cmath>

#include "../../engine/core/hall_sheets.h"
#include "devices/inst_pics_kit.h"
#include "devices/num_kit.h"
#include "include/core/SkVertices.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
constexpr int kRows = 15;
constexpr SkColor kTeeth = kRod[7];
constexpr struct { const char* name; SkColor col; } kMetal[5] = {{"Steel", 0}, {"Gold foil", 0xffdcae3e}, {"Tin", 0xffb4c3cd}, {"Bronze", 0xffc77b45}, {"Glass", 0xff8fe0d6}};  // colour: the metals themselves

struct Sheet {
  float L, R, yF, yB, foot;  // the sheet's front corners, the heights of its front and back edge, the pickups' line
  double pre, decay, damp, lowcut, size, dif, mod, rate, shim, duck, width, mix, out, tMax, preHi, decLo, decHi, swell, aside;
  int metal;
  bool frozen;
  double ahead;  // points the crests lean from the front to the back
  double trip;  // seconds the sound takes round the plate's lines once (dev_hall.h tOld)
  Sheet(const DeviceDef& d, const DeviceState& s, SkSize z) {
    const V v{d, s};
    L = 16; R = z.width() - 12; yF = z.height() - 44; yB = 62; foot = z.height() - 13;
    pre = v("pdl", 20) / 1000; decay = std::max(.05, v("decay", 2.8)); damp = v("damp", 7000); lowcut = v("lowcut", 80); size = clampd(v("size", 1), .5, 2);
    dif = std::max(.6, clampd(v("diff", 70) / 100, 0, 1));  // the engine never lets a plate go under 60 %
    mod = clampd(v("mod", 35) / 100, 0, 1); rate = clampd(v("rate", .6), .05, 3); shim = clampd(v("shim", 0) / 100, 0, 1); duck = clampd(v("duck", 0) / 100, 0, 1);
    width = clampd(v("width", 100) / 100, 0, 2); mix = clampd(v("mix", 30) / 100, 0, 1); out = clampd(std::pow(10., v("out", 0) / 40), .25, 1.4);
    preHi = hi(d, "pdl", 500) / 1000; decLo = lo(d, "decay", .2); decHi = hi(d, "decay", 30); tMax = preHi + decHi;
    const std::string f = v.text("freeze", "");
    frozen = f == "1" || f == "true";
    metal = al::hall::sheetOf(v.text("sheet", "steel"));
    swell = clampd(v("swell", 0) / 100, 0, 1); aside = clampd(v("aside", 0) / 100, 0, 1);
    const al::hall::Sheet& M = al::hall::sheet(metal);
    trip = 594. / 44100 * size * M.span; damp = std::min(20000., damp * M.top); mod = std::min(1.6, mod * M.swing);
    // the chain of all-passes in front of it holds the lows back by (1 + b) / (1 - b) samples a stage, the highs by the inverse; drawn
    // twelve times as long as it is, or nobody could see it
    ahead = M.stages * ((1 + M.bend) / (1 - M.bend) - (1 - M.bend) / (1 + M.bend)) / 48000 * 12 * 300;
  }
  // ---- where things stand
  float ground(double v) const { return yF + (yB - yF) * (float)v; }
  float lean(double v) const { return 1 - .16f * (float)v; }  // the back edge is shorter: it is further away
  float at(double u, double v) const { const float m = (L + R) / 2 + 10 * (float)v; return m + (L + (R - L) * (float)u - (L + R) / 2) * lean(v); }
  double uOf(float px, double v) const { const float m = (L + R) / 2 + 10 * (float)v; return clampd(((px - m) / lean(v) + (L + R) / 2 - L) / (R - L), 0, 1); }
  // short times get room, as in the other reverbs' pictures
  double u(double t) const { return std::log1p(clampd(t, 0, tMax) / .05) / std::log1p(tMax / .05); }
  double secs(double u) const { return .05 * std::expm1(clampd(u, 0, 1) * std::log1p(tMax / .05)); }
  static double hz(double v) { return 20 * std::pow(1000., clampd(v, 0, 1)); }
  static double depth(double hz) { return clampd(std::log(hz / 20) / std::log(1000.), 0, 1); }
  // ---- how loud it is
  // dB a second a pitch loses: Decay, the low pass at Damping once per trip, and the very top
  double loss(double f) const { return frozen ? 0 : 60 / decay + (10 * std::log10(1 + (f / damp) * (f / damp)) + .79 * std::min(4., (f / 8000) * (f / 8000))) / trip; }
  double rise() const { return std::max(.05, std::min(decay * .55, 2.6)); }  // seconds a full swell takes (dev_hall.h)
  // the wave's height `after` it began, 0 to 1: the plain fall, and the share of it that swells up first
  double shape(double after, double loss) const {
    const double plain = std::max(0., 1 - loss * after);
    if (swell <= 0 || frozen) return plain;
    const double t = rise(), up = after < t ? std::pow(after / t, 1.4) : std::max(0., 1 - loss * (after - t));
    return std::max((1 - swell) * plain, swell * up);
  }
  double keeps(double f) const { const double q = (f / lowcut) * (f / lowcut); return std::sqrt(q / (1 + q)); }
  double pressed(double t) const { return duck * std::exp(-t / .3); }  // 300 ms until it is back (dev_hall.h)
  double top(double v) const { return 30 * (1 - .25 * v) * out * std::sqrt(mix) * 1.15; }
  double high(double t, double v) const {  // the wave's height without its crests, `t` after the hit
    if (t < pre) return 0;
    return top(v) * keeps(hz(v)) * shape(t - pre, loss(hz(v)) / 60) * (1 - pressed(t));
  }
  double teeth(double t, double v) const {  // Shimmer: an octave more for every stretch of time, so the back gets it later
    if (shim <= 0 || t < pre) return 0;
    const double oct = std::max(0., std::log2(hz(v) / 200)), f = hz(v);
    const double come = clampd(((t - pre) * (1 + 4 * shim) - oct * .06) / .3, 0, 1);
    const double fall = frozen ? 1 : std::max(0., 1 - (60 / decay + .15 * (loss(f) - 60 / decay)) * (t - pre) / 60);
    return top(v) * std::sqrt(shim) * come * fall * clampd(oct, 0, 1) * (1 - pressed(t));
  }
  double sag(double t, double v) const { return pressed(t) * 17 * (.55 + .45 * std::sin(3.1416 * v)); }
  // ---- its crests
  static constexpr float kWide = 28;                // points of the width line for 100 %, on each side
  double wideMid() const { return R - 72; }         // its middle: right of "Low, from 700 Hz", also at 200 %
  double gap() const { return 15 * size * std::sqrt(al::hall::sheet(metal).span); }  // points from crest to crest on the front edge
  double bend(double v, double phase = 0) const {
    const double turns = .5 + 2.5 * std::log(rate / .05) / std::log(60.);
    return mod * 16 * std::sin(6.2832 * turns * v + phase) - ahead * (v - .5);
  }
  double turn(double uu, double by) const { return ((uu - u(pre)) * (R - L) - by) / gap(); }
  double crest(double uu, double by) const {
    const double k = (dif - .6) / .4, c = .5 + .5 * std::cos(6.2832 * turn(uu, by)), rest = .04 + .5 * k;
    return rest + (1 - rest) * std::pow(c, 5 - 4 * k);
  }
  double tooth(double uu, double by) const { const double c = .5 + .5 * std::cos(6.2832 * (2 * turn(uu, by) + .5)); return c * c * c * c * c * c; }
};

constexpr int kDeep = 2 * kRows;  // the surface's rows of points, back to front; every other one carries a line
double rowDepth(int i) { return (i + .5) / kRows; }

// what moves the sheet while sound passes. All of it is the sound: nothing here swings by itself
struct Flow {
  const Past* past = nullptr;  // null: the picture at rest, the wave one hit would make
  double now = 0;
  double rest = 1;    // how much of that wave is there: it steps aside while a real one runs
  double held = 0;    // Freeze: how loud the held sound is
  double sway = 0;    // points the free end swings: how loud the reverb is
  double press = 1;   // how hard Duck presses now
};

// The sheet as a lit surface: the height of every point, its light from the slope beside it, the back first so that what stands
// in front hides what is behind. One strip of triangles and at most one line and one row of teeth per row.
void surface(SkCanvas* c, const Sheet& S, SkColor col, const Flow& F) {
  const int n = std::max(24, (int)((S.R - S.L) / 2.2f)), W = n + 1;
  static std::vector<SkPoint> at, strip;
  static std::vector<float> high, bite, tall;  // where a point is, its share of teeth, the wave alone
  static std::vector<SkColor> ink, inks;
  static std::vector<double> secs, lit;
  at.resize((size_t)(W * (kDeep + 1))); high.assign(at.size(), 0); bite.assign(at.size(), 0); tall.assign(at.size(), 0); ink.resize(at.size());
  secs.resize((size_t)W); lit.resize((size_t)W);
  for (int k = 0; k <= n; ++k) {
    secs[(size_t)k] = S.secs((double)k / n);
    lit[(size_t)k] = !F.past ? 0 : S.frozen ? F.held : 1 + F.past->db(secs[(size_t)k]) / 60;
  }
  const double beat = 6.2832 * S.rate * F.now;
  const SkColor ground = wellGround(0xff07080c), dark = ui::mix(col, ground, .06f);
  const float most = (float)std::max(1., S.top(0));
  for (int j = 0; j <= kDeep; ++j) {
    const double v = 1 - (double)j / kDeep, f = S.hz(v), full = S.top(v) * S.keeps(f), loss = S.loss(f) / 60;
    const float x0 = S.at(0, v), x1 = S.at(1, v), y0 = S.ground(v);
    // Mod rate at its true speed: the bend runs through the crests as often a second as it says
    const double swing = F.past ? S.bend(v, beat) : S.bend(v);
    for (int k = 0; k <= n; ++k) {
      const double u = (double)k / n, t = secs[(size_t)k], after = t - S.pre;
      double h = 0, q = 0;
      if (after >= 0) {
        const double fall = S.shape(after, loss), down = 1 - S.pressed(t) * F.press;
        if (F.rest > 0) { h = F.rest * full * fall * down * S.crest(u, S.bend(v)); q = F.rest * S.teeth(t, v) * S.tooth(u, S.bend(v)); }
        if (F.past) {
          const double x = clampd(lit[(size_t)k] - 1 + S.shape(after, loss), 0, 1), run = swing + F.now * 1.1 * S.gap();  // the crests run on
          if (x > .01) h += full * std::pow(x, 1.5) * down * S.crest(u, run);
          if (S.shim > 0 && lit[(size_t)k] > .01) q += S.teeth(t, v) * std::pow(clampd(lit[(size_t)k], 0, 1), 1.5) * S.tooth(u, run);
        }
      }
      const size_t i = (size_t)(j * W + k);
      const double lie = F.press * S.sag(t, v) + (F.sway > 0 ? F.sway * u * std::sin(6.2832 * (.9 * u + .25 * v - .5 * F.now)) : 0);
      high[i] = (float)(h + q - lie);
      bite[i] = (float)q;
      tall[i] = (float)(h + q);
      at[i] = {x0 + (x1 - x0) * (float)u, y0 - high[i]};
    }
  }
  // the light comes from the upper left, from behind the shoulder
  const float dx = (S.R - S.L) / n, dy = 5;  // a row stands further away than it looks: the sheet is seen at a slant
  for (int j = 0; j <= kDeep; ++j)
    for (int k = 0; k <= n; ++k) {
      const size_t i = (size_t)(j * W + k);
      const float sx = (high[i + (k < n ? 1 : 0)] - high[i - (k > 0 ? 1 : 0)]) / (dx * (k > 0 && k < n ? 2 : 1));
      const float sy = (high[i + (size_t)(j < kDeep ? W : 0)] - high[i - (size_t)(j > 0 ? W : 0)]) / (dy * (j > 0 && j < kDeep ? 2 : 1));
      const float len = std::sqrt(1 + sx * sx + sy * sy), light = (.62f + .62f * sx - .3f * sy) / (len * 1.1f);
      const float up = (float)clampd(tall[i] / most, 0, 1), lum = (float)clampd(.05 + .47 * up + .55 * (light - .56), .03, .92);
      SkColor k0 = ui::mix(col, dark, lum);
      if (light > .74f) k0 = ui::mix(SK_ColorWHITE, k0, std::min(.55f, (light - .74f) * 2.6f));  // the edge that shines
      if (bite[i] > .5f) k0 = ui::mix(kTeeth, k0, std::min(.85f, bite[i] / 10));
      ink[i] = k0;
    }
  strip.resize((size_t)(2 * W)); inks.resize((size_t)(2 * W));
  for (int j = 0; j <= kDeep; ++j) {
    if (j) {
      for (int k = 0; k <= n; ++k) {
        const size_t a = (size_t)((j - 1) * W + k), b = (size_t)(j * W + k);
        strip[(size_t)(2 * k)] = at[a]; strip[(size_t)(2 * k + 1)] = at[b];
        inks[(size_t)(2 * k)] = ink[a]; inks[(size_t)(2 * k + 1)] = ink[b];
      }
      c->drawVertices(SkVertices::MakeCopy(SkVertices::kTriangleStrip_VertexMode, 2 * W, strip.data(), nullptr, inks.data()), SkBlendMode::kDst, SkPaint());
    }
    const bool edge = j == 0 || j == kDeep;
    if (!edge && !(j & 1)) continue;
    SkPathBuilder flat, wave, teeth;
    int pen = -1;
    for (int k = 0; k <= n; ++k) {
      const size_t i = (size_t)(j * W + k);
      const int with = edge ? 0 : bite[i] > 2 ? 2 : tall[i] > .8f ? 1 : 0;
      SkPathBuilder& b = with == 2 ? teeth : with == 1 ? wave : flat;
      if (with != pen) b.moveTo(at[k ? i - 1 : i]);
      b.lineTo(at[i]);
      pen = with;
    }
    c->drawPath(flat.detach(), stroke(white(edge ? (S.frozen ? .5f : .3f) : .07f), j == kDeep ? 2.f : 1.f));  // the front edge is thicker: it is a sheet
    if (!edge) c->drawPath(wave.detach(), stroke(ui::mix(SK_ColorWHITE, col, F.past ? .45f : .12f), 1.1f));
    if (S.shim > 0) c->drawPath(teeth.detach(), stroke(kTeeth, 1.2f));
  }
}

// where each pitch has died away: it stays to be seen while the sheet moves
double ends(const Sheet& S, double v, double quick) {  // seconds; quick: how many times faster it dies
  return S.pre + S.swell * S.rise() + 60 / (S.loss(S.hz(v)) + 60 / S.decay * (quick - 1));
}
void reach(SkCanvas* c, const Sheet& S, SkColor col) {
  if (S.frozen) return;
  for (double quick : {1 + 5 * S.aside, 1.}) {
    if (quick == 1 || S.aside > 0) {
      SkPathBuilder b;
      for (int j = 0; j <= kDeep; ++j) {
        const double v = 1 - (double)j / kDeep;
        const SkPoint p{S.at(S.u(ends(S, v, quick)), v), S.ground(v)};
        if (j) b.lineTo(p); else b.moveTo(p);
      }
      c->drawPath(b.detach(), quick > 1 ? stroke(num::kLevel, 1.3f) : stroke(withAlpha(col, .55f), 1, true, 2, 3));
    }
  }
}
SkColor metalCol(const Sheet& S, SkColor device) { return S.metal ? kMetal[S.metal].col : device; }

void sheetPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Sheet S(a.d, a.s, z);
  const SkColor col = metalCol(S, a.col);
  float x = S.L - 4;
  x += text(c, a, kMetal[S.metal].name, x, 13, col, 9.5f, 0, true) + 8;
  x += text(c, a, S.frozen ? std::string("Held") : num::ms(S.decay), x, 13, white(.85f), 9.5f) + 8;
  if (S.aside > 0 && !S.frozen) x += text(c, a, num::ms(S.decay / (1 + 5 * S.aside)) + " while it plays", x, 13, num::kLevel, 9.5f) + 8;
  x += text(c, a, "After " + num::ms(S.pre), x, 13, num::kTime, 9.5f) + 8;
  if (S.swell > 0) text(c, a, "Rises " + num::ms(S.rise()), x, 13, num::kTime, 9.5f);
  for (double t : {.1, 1., 10.}) {
    const float x = S.at(S.u(t), 0);
    c->drawLine(x, S.yF + 3, x, S.yF + 6, stroke(white(.3f), 1));
    text(c, a, t < 1 ? "100 ms" : fmt("%.0f s", t), x, S.yF + 14, white(.3f), 8, 1);
  }
  // the sound itself: a post at the back, as high as Mix leaves it
  const float px = S.at(0, 1), ph = 34 * (float)(std::sqrt(1 - S.mix) * std::min(1.1, S.out));
  if (ph > 1) c->drawRRect(cornered(SkRect::MakeLTRB(px - 2, S.yB - ph, px + 2, S.yB), 2), fill(white(a.under ? .25f : .85f)));
  if (!a.under) { surface(c, S, col, Flow{}); reach(c, S, col); }
  // which side is which
  text(c, a, S.lowcut > 25 ? "Low, from " + num::hz(S.lowcut) : std::string("Low"), S.at(0, 0) - 10, S.foot + 3, num::kPitch, 9);
  if (!S.frozen) text(c, a, "High", S.at(1, 1) + 1, S.yB - 4, num::kPitch, 9, 2);
  // the two pickups
  const float m = (float)S.wideMid(), w = S.kWide * (float)S.width;
  c->drawLine(m - w, S.foot, m + w, S.foot, stroke(white(.25f), 1));
  for (int side : {-1, 1}) c->drawCircle(m + side * w, S.foot, 3.2f, fill(white(.8f)));
  if (w > 12) { text(c, a, "L", m - w - 7, S.foot + 3, white(.5f), 8, 2); text(c, a, "R", m + w + 9, S.foot + 3, white(.5f), 8); }
}

// While it sounds the sheet itself moves: every hit runs down it as loud as it was, in every pitch as long as that pitch lasts,
// the free end swings as far as the reverb is loud, Duck presses as hard as it does now. When the sound has gone the wave of
// the settings is back. With Freeze no moment is left to tell, so the wave stands as high as the held sound is loud
void sheetMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Sheet S(a.d, a.s, z);
  const Past& p = past(a, std::max(1.5, S.pre + S.decay + S.swell * S.rise() + .1));
  Sheet Q = S;  // Step aside: the sheet as short as it is now
  if (!S.frozen) Q.decay = std::max(.05, S.decay / clampd(a.heard->rep(2, 1), 1, 6));
  const double wet = clampd(1 + dbOf(a.heard->rep(0)) / 60, 0, 1);
  double loud = S.frozen ? wet : 0, hit = 0;  // the highest wave on the sheet now; how hard the hits of the last second still press
  const double slow = Q.loss(200) / 60;
  for (const auto& q : p.v) {
    const double ago = p.now - q.t, was = 1 + q.db / 60;
    if (!S.frozen) loud = std::max(loud, was - slow * std::max(0., ago - S.pre - S.swell * S.rise()));
    if (ago < 1.5) hit = std::max(hit, std::pow(10., q.db / 20) * std::exp(-ago / .3));
  }
  const std::vector<double>& soft = falling(a, {{1 - clampd(loud / .25, 0, 1), 5}, {wet, .8}});
  Flow F;
  F.past = &p;
  F.now = a.heard->now;
  F.rest = soft[0];
  F.held = wet;
  F.sway = 7 * soft[1] * soft[1] * (1 - soft[0]);
  F.press = std::max(soft[0], std::min(1., hit * 3));
  const float px = S.at(0, 1), ph = 34 * (float)(std::sqrt(1 - S.mix) * std::min(1.1, S.out) * clampd(1 + p.db(0) / 60, 0, 1));
  if (ph > 1) c->drawRect(SkRect::MakeLTRB(px - 2, S.yB - ph, px + 2, S.yB), fill(white(.9f)));
  surface(c, Q, metalCol(S, a.col), F);
  reach(c, S, metalCol(S, a.col));
}

void sheetHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Sheet S(d, s, z);
  auto put = [&](const char* id, double x, double y, SkColor col, std::string tag, const char* key, std::function<double(SkPoint)> to) {
    const double a = lo(d, key, 0), b = hi(d, key, 1);
    o.push_back(handle(id, (float)x, (float)y, col, std::move(tag), {key}, [=](DeviceState& s, SkPoint p, SkPoint) { s.v[key] = clampd(to(p), a, b); }));
  };
  const double front = rowDepth(0), third = rowDepth(kRows / 3), us = S.u(S.pre);
  put("mix", S.at(0, 1), S.yB - 34 * std::sqrt(1 - S.mix) * std::min(1.1, S.out), SK_ColorWHITE, "Effect amount " + pct(S.mix * 100), "mix",
      [S](SkPoint p) { const double h = clampd((S.yB - p.y()) / (34 * std::min(1.1, S.out)), 0, 1); return 100 * (1 - h * h); });
  put("pre", S.at(us, front), S.ground(front) - 20, d.color, "Pre-delay " + num::ms(S.pre), "pdl", [S, front](SkPoint p) { return 1000 * S.secs(S.uOf(p.x(), front)); });
  put("decay", S.at(S.u(S.pre + S.decay), front), S.ground(front), d.color, "Decay " + msText(S.decay), "decay", [S, front](SkPoint p) { return S.secs(S.uOf(p.x(), front)) - S.pre; });
  const double x3 = us + 3 * S.gap() / (S.R - S.L);
  const double asideAt = .4, full = 60 / S.loss(S.hz(asideAt)), rest = S.loss(S.hz(asideAt)) - 60 / S.decay;
  put("aside", S.at(S.u(ends(S, asideAt, 1 + 5 * S.aside)), asideAt), S.ground(asideAt), num::kLevel, "Step aside " + pct(S.aside * 100), "aside", [S, asideAt, full, rest](SkPoint p) {
    const double t = std::min(full, std::max(.02, S.secs(S.uOf(p.x(), asideAt)) - S.pre - S.swell * S.rise()));
    return 100 * ((60 / t - rest) * S.decay / 60 - 1) / 5;
  });
  put("swell", S.at(us + (S.u(S.pre + S.rise()) - us) * S.swell, .75), S.ground(.75) - 26, num::kTime, "Swell " + pct(S.swell * 100), "swell",
      [S, us](SkPoint p) { return 100 * (S.uOf(p.x(), .75) - us) / std::max(1e-6, S.u(S.pre + S.rise()) - us); });
  put("size", S.at(x3, third), S.ground(third) - S.high(S.secs(x3), third), kSoft, fmt("Size %.2f x", S.size), "size",
      [S, third, us](SkPoint p) { return (S.uOf(p.x(), third) - us) * (S.R - S.L) / 45; });
  auto pitch = [S](SkPoint p) { return S.hz((S.yF - p.y()) / (S.yF - S.yB)); };
  const double vl = S.depth(S.lowcut), vd = S.depth(S.damp);
  put("lo", S.at(0, vl), S.ground(vl), kTone, "Low cut " + hzText(S.lowcut), "lowcut", pitch);
  const double top = al::hall::sheet(S.metal).top;
  put("hi", S.at(1, vd), S.ground(vd), kTone, "Damping " + hzText(S.damp / top), "damp", [pitch, top](SkPoint p) { return pitch(p) / top; });
  put("shim", S.at(.74, 1), S.yB - 4 - 28 * S.shim, kTeeth, "Shimmer " + pct(S.shim * 100), "shim", [S](SkPoint p) { return 100 * (S.yB - 4 - p.y()) / 28; });
  put("duck", S.at(0, front) + 12, S.ground(front) + 2 + 17 * S.duck, kAmber, "Duck " + pct(S.duck * 100), "duck", [S, front](SkPoint p) { return 100 * (p.y() - S.ground(front) - 2) / 17; });
  put("width", S.wideMid() + S.kWide * S.width, S.foot, SK_ColorWHITE, "Stereo width " + pct(S.width * 100), "width", [S](SkPoint p) { return 100 * (p.x() - S.wideMid()) / S.kWide; });
}
}  // namespace

bool isPlate(const DeviceState& s) { auto it = s.s.find("mode"); return s.type == "hall" && it != s.s.end() && it->second == "plate"; }
void platePaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi& u) { sheetPaint(c, z, a, u); }
void plateMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi& u) { sheetMove(c, z, a, u); }
void plateHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi& u, std::vector<PicHandle>& o) { sheetHandles(d, s, z, u, o); }

}  // namespace fn::dev
