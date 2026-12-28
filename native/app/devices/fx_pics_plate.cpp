// Fortuan Native: the plate reverb's picture (Hall with Type Plate; Ilja, 28 Dec 2026: "each function should have its own shape
// on the visual part ... you can understand how the sound would sound just by looking at it"). It is the sheet itself, seen from
// the front, with the wave one hit makes in it: left to right is time, front to back low to high notes, the height is how loud.
// Nothing swings for show: every line stands where the engine's own numbers (engine/core/dev_hall.h) put it.
//   Decay       how far the wave runs along the sheet        Pre-delay   the still part before it starts
//   Damping     the back (highs) goes flat sooner            Low cut     the front (lows) lies flat
//   Size        how far apart the crests stand               Diffusion   sharp single crests, or one that swells together
//   Modulation  crests bend like a snake, Mod rate how often Shimmer     violet teeth that climb to the back
//   Duck        the hit presses a dent into the sheet        Width       how far apart the two pickups stand
//   Mix         the post (the sound itself) against the wave Output      how high all of it stands
//   Freeze      the wave runs on to the end as high as it began
#include <algorithm>
#include <cmath>

#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
constexpr int kRows = 15;
constexpr SkColor kTeeth = kRod[7];

struct Sheet {
  float L, R, yF, yB, foot;  // the sheet's front corners, the heights of its front and back edge, the pickups' line
  double pre, decay, damp, lowcut, size, dif, mod, rate, shim, duck, width, mix, out, tMax, preHi, decLo, decHi;
  bool frozen;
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
    trip = 594. / 44100 * size;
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
  double keeps(double f) const { const double q = (f / lowcut) * (f / lowcut); return std::sqrt(q / (1 + q)); }
  double pressed(double t) const { return duck * std::exp(-t / .3); }  // 300 ms until it is back (dev_hall.h)
  double top(double v) const { return 30 * (1 - .25 * v) * out * std::sqrt(mix) * 1.15; }
  double high(double t, double v) const {  // the wave's height without its crests, `t` after the hit
    if (t < pre) return 0;
    return top(v) * keeps(hz(v)) * std::max(0., 1 - loss(hz(v)) * (t - pre) / 60) * (1 - pressed(t));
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
  double gap() const { return 15 * size; }  // points from crest to crest on the front edge
  double bend(double v) const {
    const double turns = .5 + 2.5 * std::log(rate / .05) / std::log(60.);
    return mod * 16 * std::sin(6.2832 * turns * v);
  }
  double turn(double uu, double v) const { return ((uu - u(pre)) * (R - L) - bend(v)) / gap(); }
  double crest(double uu, double v) const {
    const double k = (dif - .6) / .4, c = .5 + .5 * std::cos(6.2832 * turn(uu, v)), rest = .04 + .5 * k;
    return rest + (1 - rest) * std::pow(c, 5 - 4 * k);
  }
  double tooth(double uu, double v) const { return std::pow(.5 + .5 * std::cos(6.2832 * (2 * turn(uu, v) + .5)), 6); }
};

double rowDepth(int i) { return (i + .5) / kRows; }

void sheetPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Sheet S(a.d, a.s, z);
  const SkColor col = a.col, ground = wellGround(0xff07080c);
  text(c, a, "Plate", S.L - 4, 13, col, 9.5f, 0, true);
  text(c, a, S.frozen ? std::string("held") : msText(S.decay) + " \xC2\xB7 after " + msText(S.pre), S.L + 28, 13, white(.5f), 9);
  // the sheet
  SkPathBuilder rim;
  rim.moveTo(S.at(0, 0), S.yF).lineTo(S.at(0, 1), S.yB).lineTo(S.at(1, 1), S.yB).lineTo(S.at(1, 0), S.yF).close();
  c->drawPath(rim.snapshot(), fill(withAlpha(col, .07f)));
  c->drawPath(rim.detach(), stroke(white(S.frozen ? .5f : .22f), 1));
  c->drawRect(SkRect::MakeLTRB(S.at(0, 0), S.yF, S.at(1, 0), S.yF + 3), fill(white(S.frozen ? .5f : .22f)));  // its edge: it is thin
  for (double t : {.1, 1., 10.}) {
    const float x = S.at(S.u(t), 0);
    c->drawLine(x, S.yF + 3, x, S.yF + 6, stroke(white(.3f), 1));
    text(c, a, t < 1 ? "100 ms" : fmt("%.0f s", t), x, S.yF + 14, white(.3f), 8, 1);
  }
  // the sound itself: a post at the back, as high as Mix leaves it
  const float px = S.at(0, 1), ph = 34 * (float)(std::sqrt(1 - S.mix) * std::min(1.1, S.out));
  if (ph > 1) c->drawRRect(cornered(SkRect::MakeLTRB(px - 2, S.yB - ph, px + 2, S.yB), 2), fill(white(a.under ? .25f : .85f)));
  // the wave, from the back to the front: what stands in front hides what is behind it
  for (int i = kRows - 1; i >= 0; --i) {
    const double v = rowDepth(i);
    const float y0 = S.ground(v), x0 = S.at(0, v), x1 = S.at(1, v);
    const int n = (int)((x1 - x0) / 1.5f);
    SkPathBuilder line, wave, teeth;
    bool on = false, bites = false;
    for (int k = 0; k <= n; ++k) {
      const double u = (double)k / n, t = S.secs(u), h = S.high(t, v);
      const float x = x0 + (x1 - x0) * (float)u, base = y0 + (float)S.sag(t, v), y = base - (float)(h * S.crest(u, v));
      if (k) line.lineTo(x, y); else line.moveTo(x, y);
      if (h > .7) { if (on) wave.lineTo(x, y); else wave.moveTo(x, y); }
      on = h > .7;
      const double q = S.teeth(t, v) * S.tooth(u, v);
      if (q > .7) { if (bites) teeth.lineTo(x, y - (float)q); else teeth.moveTo(x, y); teeth.lineTo(x, y - (float)q); }
      else if (bites) teeth.lineTo(x, y);
      bites = q > .7;
    }
    SkPathBuilder body(line.snapshot());
    const float under = y0 + (S.yF - S.yB) / kRows + 1 + (float)(S.duck * 17);
    body.lineTo(x1, std::min(under, S.yF)).lineTo(x0, std::min(under, S.yF)).close();
    c->drawPath(body.detach(), fill(ui::mix(col, ground, .08f)));
    c->drawPath(line.detach(), stroke(white(.13f), 1));
    c->drawPath(wave.detach(), stroke(withAlpha(col, 1 - .35f * (float)v), 1.4f));
    if (S.shim > 0) c->drawPath(teeth.detach(), stroke(kTeeth, 1.2f));
  }
  // which side is which
  text(c, a, "Low", S.at(0, 0) - 10, S.yF + 14, kTone, 8);
  if (!S.frozen) text(c, a, "High", S.at(1, 1) + 1, S.yB - 4, kTone, 8, 2);
  // the two pickups
  const float m = (S.L + S.R) / 2, w = 52 * (float)S.width;
  c->drawLine(m - w, S.foot, m + w, S.foot, stroke(white(.25f), 1));
  for (int side : {-1, 1}) c->drawCircle(m + side * w, S.foot, 3.2f, fill(white(.8f)));
  if (w > 12) { text(c, a, "L", m - w - 7, S.foot + 3, white(.5f), 8, 2); text(c, a, "R", m + w + 9, S.foot + 3, white(.5f), 8); }
}

// while it sounds: every hit runs down the sheet as loud as it was, in every pitch as long as that pitch lasts. With Freeze no
// moment is left to tell, so the wave stands as high as the held sound is loud
void sheetMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Sheet S(a.d, a.s, z);
  const Past& p = past(a, S.pre + S.decay + .1);
  const double held = clampd(1 + dbOf(a.heard->rep(0)) / 60, 0, 1);
  const float px = S.at(0, 1), ph = 34 * (float)(std::sqrt(1 - S.mix) * std::min(1.1, S.out) * clampd(1 + p.db(0) / 60, 0, 1));
  if (ph > 1) c->drawRect(SkRect::MakeLTRB(px - 2, S.yB - ph, px + 2, S.yB), fill(white(.9f)));
  for (int i = kRows - 1; i >= 0; --i) {
    const double v = rowDepth(i), f = S.hz(v), most = S.top(v) * S.keeps(f), loss = S.loss(f) / 60;
    if (most < .7) continue;
    const float y0 = S.ground(v), x0 = S.at(0, v), x1 = S.at(1, v);
    const int n = (int)((x1 - x0) / 2.5f);
    SkPathBuilder b;
    bool on = false;
    for (int k = (int)(S.u(S.pre) * n); k <= n; ++k) {
      const double u = (double)k / n, t = S.secs(u);
      const double now = S.frozen ? held : 1 + p.db(t) / 60 - loss * std::max(0., t - S.pre);
      if (!S.frozen && 1 - loss * (t - S.pre) <= 0) break;  // nothing of this pitch lasts longer
      const double h = most * clampd(now, 0, 1) * (1 - S.pressed(t));
      if (h > .7) {
        const float x = x0 + (x1 - x0) * (float)u, y = y0 + (float)(S.sag(t, v) - h * S.crest(u, v));
        if (on) b.lineTo(x, y); else b.moveTo(x, y);
      }
      on = h > .7;
    }
    c->drawPath(b.detach(), stroke(white(.85f - .35f * (float)v), 1.4f));
  }
}

void sheetHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Sheet S(d, s, z);
  auto put = [&](const char* id, double x, double y, SkColor col, std::string tag, const char* key, std::function<double(SkPoint)> to) {
    const double a = lo(d, key, 0), b = hi(d, key, 1);
    o.push_back(handle(id, (float)x, (float)y, col, std::move(tag), {key}, [=](DeviceState& s, SkPoint p, SkPoint) { s.v[key] = clampd(to(p), a, b); }));
  };
  const double front = rowDepth(0), third = rowDepth(kRows / 3), us = S.u(S.pre);
  put("mix", S.at(0, 1), S.yB - 34 * std::sqrt(1 - S.mix) * std::min(1.1, S.out), SK_ColorWHITE, "Mix " + pct(S.mix * 100), "mix",
      [S](SkPoint p) { const double h = clampd((S.yB - p.y()) / (34 * std::min(1.1, S.out)), 0, 1); return 100 * (1 - h * h); });
  put("pre", S.at(us, front), S.ground(front) - 20, d.color, "Pre-delay " + msText(S.pre), "pdl", [S, front](SkPoint p) { return 1000 * S.secs(S.uOf(p.x(), front)); });
  put("decay", S.at(S.u(S.pre + S.decay), front), S.ground(front), d.color, "Decay " + msText(S.decay), "decay", [S, front](SkPoint p) { return S.secs(S.uOf(p.x(), front)) - S.pre; });
  const double x3 = us + 3 * S.gap() / (S.R - S.L);
  put("size", S.at(x3, third), S.ground(third) - S.high(S.secs(x3), third), kSoft, fmt("Size %.2f x", S.size), "size",
      [S, third, us](SkPoint p) { return (S.uOf(p.x(), third) - us) * (S.R - S.L) / 45; });
  auto pitch = [S](SkPoint p) { return S.hz((S.yF - p.y()) / (S.yF - S.yB)); };
  const double vl = S.depth(S.lowcut), vd = S.depth(S.damp);
  put("lo", S.at(0, vl), S.ground(vl), kTone, "Low cut " + hzText(S.lowcut), "lowcut", pitch);
  put("hi", S.at(1, vd), S.ground(vd), kTone, "Damping " + hzText(S.damp), "damp", pitch);
  put("shim", S.at(.74, 1), S.yB - 4 - 28 * S.shim, kTeeth, "Shimmer " + pct(S.shim * 100), "shim", [S](SkPoint p) { return 100 * (S.yB - 4 - p.y()) / 28; });
  put("duck", S.at(0, front) + 12, S.ground(front) + 2 + 17 * S.duck, kAmber, "Duck " + pct(S.duck * 100), "duck", [S, front](SkPoint p) { return 100 * (p.y() - S.ground(front) - 2) / 17; });
  put("width", (S.L + S.R) / 2 + 52 * S.width, S.foot, SK_ColorWHITE, "Width " + pct(S.width * 100), "width", [S](SkPoint p) { return 100 * (p.x() - (S.L + S.R) / 2) / 52; });
}
}  // namespace

bool isPlate(const DeviceState& s) { auto it = s.s.find("mode"); return s.type == "hall" && it != s.s.end() && it->second == "plate"; }
void platePaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi& u) { sheetPaint(c, z, a, u); }
void plateMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi& u) { sheetMove(c, z, a, u); }
void plateHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi& u, std::vector<PicHandle>& o) { sheetHandles(d, s, z, u, o); }

}  // namespace fn::dev
