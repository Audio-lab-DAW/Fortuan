// Fortuan Native: the devices that move a filter, as a dot in a field (Auto Filter, Phaser; Ilja, 28 Dec 2026: "a dot in a field,
// and I want everything to represent information, and colours, movements ... so you understand what's happening").
//   the field    left to right is pitch, up is loudness. A point in the device's colour: that much of the pitch comes through.
//                Red: it is taken away. White: it comes out louder than it went in
//   the dot      where the filter stands, at the height of what it does there. Bigger: louder sound. Orange: Drive heats it
//   blue         the LFO: the row of dots is its way, one every 1/30 second. Close together it is slow there, far apart fast, so
//                every shape looks like itself: a sine crowds at both ends, a saw stands even, a square is two heaps
//   the ring     the LFO's clock: one turn is one cycle; the larger, the longer it takes
//   green        the envelope follower: how far a loud sound pushes the dot, and which way
// While sound passes the engine tells where the dot is and who moved it there (AutoFilter::drRead, fx2::Phaser::drRead). The
// curves are the engine's own (native/engine/core/dev_filt.h, dev_fx2.h).
#include <algorithm>
#include <cmath>
#include <complex>

#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"
#include "devices/pass_mix.h"

namespace fn::dev {
using namespace pic;
using namespace pic::fxc;

namespace {
using Cx = std::complex<double>;
constexpr double kLoud = .25;   // what the follower hears of a loud sound: the arm at rest shows that
constexpr float kStep = 7.2f;   // from point to point of the field

// the vowels A E I O U: pitch, dB and width of five formants (dev_filt.h kVow)
constexpr double kVowels[5][15] = {{600, 1040, 2250, 2450, 2750, 0, -7, -9, -9, -20, 60, 70, 110, 120, 130}, {400, 1620, 2400, 2800, 3100, 0, -12, -9, -12, -18, 40, 80, 100, 120, 120},
    {250, 1750, 2600, 3050, 3340, 0, -30, -16, -22, -28, 60, 90, 100, 120, 120}, {400, 750, 2400, 2600, 2900, 0, -11, -21, -20, -40, 40, 80, 100, 120, 120},
    {350, 600, 2400, 2675, 2950, 0, -20, -32, -28, -36, 40, 80, 100, 120, 120}};

struct Field {
  bool phaser;
  float L = 10, R, T = 22, B, railL, railE;
  double home, q, drive, mix, out, lfo, env, relMs, rate, vowel, ty, fb;  // lfo, env: octaves each way at the most
  std::string type, shape;
  bool synced = false;
  ParamDef rateP;
  Field(const DeviceDef& d, const DeviceState& s, SkSize z) : phaser(d.type == "phaser") {
    const V v{d, s};
    R = z.width() - 10; B = z.height() - (phaser ? 30 : 40); railL = B + 9; railE = B + 19;
    mix = clampd(v("mix", 100) / 100, 0, 1);
    home = phaser ? 900 : clampd(v("freq", 1200), 20, 20000);
    q = v("res", 1.2); drive = phaser ? 0 : clampd(v("drive", 0) / 100, 0, 1); out = phaser ? 0 : v("out", 0);
    lfo = phaser ? clampd(v("depth", 70) / 100, 0, 1) : clampd(v("lamt", 0) / 100, 0, 1) * 4;
    env = phaser ? 0 : clampd(v("env", 0) / 100, -1, 1) * 14; relMs = v("erel", 120);
    vowel = clampd(v("vowel", 1), 0, 4); ty = clampd(v("ty", 0) / 100, 0, 1); fb = clampd(v("fb", 45), 0, 90) / 100 * .85;
    type = v.text("type", "lp24"); shape = phaser ? "sine" : v.text("lshape", "sine");
    const char* rk = phaser ? "rate" : "lrate";
    if (const ParamDef* p = d.param(rk)) rateP = *p;
    rate = std::max(.01, v(rk, .5));
    if (const double beats = phaser ? 0 : noteBeats(v.text("lsync", "free")); beats > 0) { synced = true; rate = 1 / (beats * beatSecs()); }
  }
  // ---- places
  float x(double hz) const { return L + (R - L) * (float)(std::log(clampd(hz, 20, 20000) / 20) / std::log(1000.)); }
  double hz(float px) const { return 20 * std::pow(1000., clampd((px - L) / (R - L), 0, 1)); }
  float y(double db) const { return T + (B - T) * (float)((18 - clampd(db, -36, 18)) / 54); }
  double wave(double p) const {  // the LFO as the engine makes it
    p -= std::floor(p);
    if (shape == "triangle") return 1 - 4 * std::fabs(p + .25 - std::floor(p + .25) - .5);
    if (shape == "sawtooth") return 2 * p - 1;
    if (shape == "square") return p < .5 ? 1 : -1;
    return std::sin(6.283185307179586 * p);
  }
  // the filter's pitch with the LFO at w (-1..1) and the follower at e octaves
  double at(double w, double e = 0) const { return phaser ? std::max(20., 900 + 700 * lfo * w) : clampd(home * std::pow(2., lfo * w + e), 20, 20000); }
  // ---- what comes through at a pitch while the filter stands at f, in dB
  double db(double hz, double f) const {
    // the engine's filters bend a little towards the top of the band; at 48 kHz (Auto Filter runs twice as fast)
    const double sr = phaser ? 48000 : 96000, w = std::tan(3.14159265 * std::min(hz, sr * .45) / sr) / std::tan(3.14159265 * std::min(f, sr * .45) / sr);
    const Cx s(0, w), late = std::exp(Cx(0, -6.283185307179586 * hz / sr));  // one sample: what a loop hears of itself
    auto two = [&](double Q, int out) {  // 0 low, 1 band, 2 high, 3 notch
      const Cx den = s * s + s / Q + 1.;
      return (out == 0 ? Cx(1) : out == 1 ? s / Q : out == 2 ? s * s : s * s + 1.) / den;
    };
    const double r = clampd(std::log(std::max(.5, q) / .5) / std::log(50.), 0, 1), Q = .5 * std::exp(r * std::log(50.));
    Cx h;
    if (phaser) {
      const Cx a = (s * s - s / .6 + 1.) / (s * s + s / .6 + 1.), all = a * a * a * a * a * a;
      return 20 * std::log10(std::max(1e-4, std::abs((1 - mix * .5) + mix * all / (1. - fb * late * all))));
    }
    if (type == "lp12") h = two(Q, 0);
    else if (type == "hp12") h = two(Q, 2);
    else if (type == "bp") h = two(Q, 1);
    else if (type == "notch") h = two(Q, 3);
    else if (type == "ms20") h = two(.5 * std::exp(r * std::log(40.)), 0);
    else if (type == "peak") { const double A = std::pow(10., 12 / 40.); h = (s * s + s * A / Q + 1.) / (s * s + s / (A * Q) + 1.); }
    else if (type == "dial") h = passMix((float)ty).gain((float)w, (float)(.7071 * std::exp(r * 2.4)));
    else if (type == "ladder") { const Cx p = 1. + s; h = (1 + r) / (p * p * p * p + 4 * r); }
    else if (type == "diode") { const Cx p = 1. + s, g = 1. / ((1. + s / 1.3) * p * p * p), high = Cx(0, hz) / Cx(120, hz); h = g / (1. + 4.6 * r * late * high * g); }
    else if (type == "comb") { const double g = clampd(q, -.95, .95); h = (1 - std::fabs(g)) / (1. - g * std::exp(Cx(0, -6.283185307179586 * hz / f)) / (1. + Cx(0, hz / 12000))); }
    else if (type == "formant") {
      const int i = std::min(3, (int)vowel);
      const double t = vowel - i;
      auto mid = [&](int k) { return kVowels[i][k] + (kVowels[i + 1][k] - kVowels[i][k]) * t; };
      for (int j = 0; j < 5; ++j) { const double sh = f / 1200, c = mid(j) * sh, wide = mid(j + 10) * sh; const Cx u(0, hz / c); h += 1.6 * std::pow(10., mid(j + 5) / 20) * (u * wide / c) / (u * u + u * wide / c + 1.); }
    } else {
      const bool high = type == "hp24";
      h = two(.5411961, high ? 2 : 0) * two(1.3065630 * std::exp(r * std::log(20.)), high ? 2 : 0);
    }
    return 20 * std::log10(std::max(1e-4, std::abs((1 - mix) + mix * h))) + out;
  }
  float dotY(double f) const { return std::clamp(y(db(f, f)), T + 4, B - 4); }
  float ring() const { return 13 + 17 * (1 - (float)clampd(rateP.toNorm(clampd(rate, rateP.lo, rateP.hi)), 0, 1)); }  // slow: large
};

// The field with the filter at f; `loud` 0..1: how much sound is in it (the still picture: all of it)
void points(SkCanvas* c, const Field& F, SkColor col, double f, double loud) {
  SkPathBuilder through, more, gone;
  for (float x = F.L + kStep / 2; x < F.R; x += kStep) {
    const double db = F.db(F.hz(x), f);
    const float line = F.y(db), zero = F.y(0);
    for (float y = F.B - kStep / 2; y > F.T; y -= kStep) {
      if (y >= line) {
        const float near = std::max(0.f, 1 - (y - line) / 26);  // the edge stands out: that is the shape
        (y < zero - 1 ? more : through).addCircle(x, y, (.9f + 1.3f * near) * (float)(.55 + .45 * loud));
      } else if (y >= zero) gone.addCircle(x, y, .8f);
    }
  }
  c->drawPath(gone.detach(), fill(withAlpha(kBand[0], .5f)));
  c->drawPath(through.detach(), fill(withAlpha(col, (float)(.35 + .6 * loud))));
  c->drawPath(more.detach(), fill(white((float)(.4 + .55 * loud))));
}

SkColor heat(const Field& F) { return ui::mix(0xffff7a3c, SK_ColorWHITE, (float)F.drive); }  // colour: Drive heats the dot

void rails(SkCanvas* c, const Field& F, const PicArgs& a) {
  const float h = F.x(F.home);
  c->drawLine(F.L, F.railL, F.R, F.railL, stroke(white(.08f), 1));
  if (F.lfo > .005) c->drawLine(F.x(F.at(-1)), F.railL, F.x(F.at(1)), F.railL, stroke(kSoft, 2));
  text(c, a, "LFO", F.L, F.railL - 2.5f, withAlpha(kSoft, .8f), 7.5f);
  if (!F.phaser) {
    c->drawLine(F.L, F.railE, F.R, F.railE, stroke(white(.08f), 1));
    const float e = F.x(F.at(0, F.env * kLoud));
    if (std::fabs(e - h) > 1) {
      c->drawLine(h, F.railE, e, F.railE, stroke(kTone, 2));
      // Env speed: how it falls back, one dot every 80 ms
      SkPathBuilder b;
      for (int i = 1; i < 14; ++i) if (const float x = h + (e - h) * (float)std::exp(-i * 80 / F.relMs); std::fabs(x - h) > 1.5f) b.addCircle(x, F.railE, 1.5f);
      c->drawPath(b.detach(), fill(white(.8f)));
    }
    text(c, a, "Env", F.L, F.railE - 2.5f, withAlpha(kTone, .8f), 7.5f);
  }
  vline(c, h, F.B, F.phaser ? F.railL + 3 : F.railE + 3, stroke(white(.35f), 1));  // home: the knob's place
  for (double hz : {100., 1000., 10000.}) text(c, a, hz < 1000 ? "100" : hz < 10000 ? "1k" : "10k", F.x(hz), (F.phaser ? F.railL : F.railE) + 11, white(.28f), 8, 1);
}

void clock(SkCanvas* c, const Field& F, float x, float y, double ph) {
  const float r = F.ring();
  c->drawCircle(x, y, r, stroke(withAlpha(kSoft, .28f), 1));
  if (ph < 0) return;
  SkPathBuilder b;
  b.addArc(SkRect::MakeXYWH(x - r, y - r, 2 * r, 2 * r), -90, (float)(360 * ph));
  c->drawPath(b.detach(), stroke(kSoft, 2));
}

void fieldPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Field F(a.d, a.s, z);
  const float w = text(c, a, "Moves", F.L, 13, a.col, 9.5f, 0, true);
  const std::string speed = fmt(F.rate >= 1 ? "%.1f Hz" : "%.2f Hz", F.rate);
  text(c, a, F.phaser ? speed + " \xC2\xB7 " + pct(F.lfo * 100) : hzText(F.home) + (F.lfo > .005 ? " \xC2\xB7 " + speed : std::string()), F.L + w + 6, 13, white(.5f), 9);
  hline(c, F.y(0), F.L, F.R, stroke(white(.14f), 1, true, 2, 3));  // as loud as it came
  rails(c, F, a);
  if (a.under) return;
  points(c, F, a.col, F.at(0), 1);
  const float x = F.x(F.at(0)), y = F.dotY(F.at(0));
  if (F.lfo > .005) {
    // the way of one cycle, a dot every 1/30 second (a cycle of over 3 seconds: 90 dots, they touch anyway)
    SkPathBuilder way;
    const int n = (int)clampd(std::lround(30 / F.rate), 2, 90);
    for (int i = 0; i < n; ++i) { const double f = F.at(F.wave((i + .25) / n)); way.addCircle(F.x(f), F.dotY(f), 1.6f); }
    c->drawPath(way.detach(), fill(withAlpha(kSoft, .9f)));
    clock(c, F, x, y, -1);
  }
  c->drawCircle(x, y, 6.5f, fill(withAlpha(SK_ColorBLACK, .6f)));
  c->drawCircle(x, y, 4.8f, fill(heat(F)));
}

bool fieldTold(const std::vector<float>& r) { return r.size() == 2 ? r[1] > kQuiet : r.size() == 5 && r[4] > kQuiet; }

struct Went { std::vector<std::pair<double, double>> v; double loud = 0, t = 0; };  // when and where the dot was

void fieldMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const Field F(a.d, a.s, z);
  const Heard& h = *a.heard;
  const double ph = F.phaser ? h.rep(0) : h.rep(3), peak = F.phaser ? h.rep(1) : h.rep(4);
  const double byLfo = F.phaser ? 0 : h.rep(1) / 1200, byEnv = F.phaser ? 0 : h.rep(2) / 1200;
  const double f = F.phaser ? F.at(F.wave(ph)) : clampd(F.home * std::pow(2., h.rep(0) / 1200), 20, 20000);
  if (!h.kept) h.kept = std::make_shared<Went>();
  Went& W = *std::static_pointer_cast<Went>(h.kept);
  W.loud = std::max(clampd((dbOf(peak) + 54) / 54, 0, 1), W.loud - std::max(0., h.now - W.t) * 1.5);
  W.t = h.now;
  if (W.v.empty() || h.now > W.v.back().first) W.v.push_back({h.now, f});
  while (W.v.size() > 1 && W.v.front().first < h.now - 1) W.v.erase(W.v.begin());
  points(c, F, a.col, f, W.loud);
  const float x = F.x(f), y = F.dotY(f);
  // where it was in the last second
  for (size_t i = 0; i + 1 < W.v.size(); ++i) {
    const float left = 1 - (float)clampd(h.now - W.v[i].first, 0, 1);
    c->drawCircle(F.x(W.v[i].second), F.dotY(W.v[i].second), .8f + 1.4f * left, fill(withAlpha(F.env != 0 && F.lfo < .005 ? kTone : kSoft, .15f + .7f * left)));
  }
  // who moved it there: the LFO's share, then the follower's
  if (F.phaser) c->drawCircle(x, F.railL, 3.2f, fill(kSoft));
  else {
    if (F.lfo > .005) c->drawCircle(F.x(F.home * std::pow(2., byLfo)), F.railL, 3.2f, fill(kSoft));
    if (std::fabs(F.env) > .01) {
      const float e = F.x(F.home * std::pow(2., byEnv));
      c->drawLine(F.x(F.home), F.railE, e, F.railE, stroke(kTone, 4));
      c->drawCircle(e, F.railE, 3.2f, fill(kTone));
    }
  }
  if (F.lfo > .005) clock(c, F, F.x(F.at(0)), F.dotY(F.at(0)), ph);
  vline(c, x, y, F.B, stroke(white(.25f), 1));
  const float r = 3.6f + 3.4f * (float)W.loud;
  c->drawCircle(x, y, r + 1.8f, fill(withAlpha(SK_ColorBLACK, .6f)));
  c->drawCircle(x, y, r, fill(heat(F)));
}

void fieldHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const Field F(d, s, z);
  const V v{d, s};
  const float x = F.x(F.at(0)), y = F.dotY(F.at(0));
  if (F.phaser) {
    const double was = v("fb", 45), a = lo(d, "fb", 0), b = hi(d, "fb", 90);
    o.push_back(handle("fb", x, y, d.color, "Feedback " + pct(was), {"fb"}, [=](DeviceState& s, SkPoint, SkPoint by) { s.v["fb"] = clampd(was - by.y() / (F.B - F.T) * 150, a, b); }));
  } else {
    // left and right: the cutoff, where the pointer is. Up and down: the resonance, by how far it moved
    const ParamDef* rp = d.param("res");
    const double was = v("res", 1.2), a = lo(d, "freq", 30), b = hi(d, "freq", 18000);
    const ParamDef q = rp ? *rp : ParamDef{};
    o.push_back(handle("cut", x, y, d.color, "Cutoff " + hzText(F.home) + " \xC2\xB7 " + q.label + " " + q.format(was), {"freq", "res"}, [=](DeviceState& s, SkPoint p, SkPoint by) {
      s.v["freq"] = clampd(F.hz(p.x()), a, b);
      s.v["res"] = clampd(q.fromNorm(clampd(q.toNorm(was) - by.y() / (F.B - F.T) * 1.3, 0, 1)), q.lo, q.hi);
    }));
    if (F.type == "dial") {  // the Type, along the top: Low, Band, High, Notch
      const ParamDef* t = d.param("ty");
      PicHandle h = handle("type", F.L + (F.R - F.L) * (float)F.ty, F.T, kSoft, "Type " + (t ? t->format(F.ty * 100) : std::string()), {"ty"}, [F](DeviceState& s, SkPoint p, SkPoint) { s.v["ty"] = clampd((p.x() - F.L) / (F.R - F.L), 0, 1) * 100; });
      h.look = PicHandle::Ring;
      h.reach = 9;
      o.push_back(h);
    }
  }
  auto ring = [&](const char* id, float px, float py, SkColor col, std::string tag, const char* key, std::function<double(SkPoint)> to) {
    const double a = lo(d, key, 0), b = hi(d, key, 100);
    PicHandle h = handle(id, px, py, col, std::move(tag), {key}, [=](DeviceState& s, SkPoint p, SkPoint) { s.v[key] = clampd(to(p), a, b); });
    h.look = PicHandle::Ring;
    h.reach = 9;
    o.push_back(h);
  };
  // the far end of the LFO's way, and of what a loud sound does
  if (F.phaser) ring("depth", F.x(F.at(1)), F.railL, kSoft, "Depth " + pct(F.lfo * 100), "depth", [F](SkPoint p) { return (F.hz(p.x()) - 900) / 7; });
  else {
    ring("sweep", F.x(F.at(1)), F.railL, kSoft, "LFO amount " + pct(F.lfo * 25), "lamt", [F](SkPoint p) { return std::log2(F.hz(p.x()) / F.home) * 25; });
    ring("env", F.x(F.at(0, F.env * kLoud)), F.railE, kTone, fmt("Env amount %+.0f%%", F.env / 14 * 100), "env", [F](SkPoint p) { return std::log2(F.hz(p.x()) / F.home) / kLoud / 14 * 100; });
  }
  // the clock: pulled wider one turn takes longer. With Rate sync the song sets it
  if (F.lfo > .005 && !F.synced) {
    const ParamDef rp = F.rateP;
    const float side = x > (F.L + F.R) / 2 ? -1.f : 1.f;
    ring("rate", x + side * F.ring(), y, kSoft, fmt(F.rate >= 1 ? "Rate %.1f Hz" : "Rate %.2f Hz", F.rate), F.phaser ? "rate" : "lrate",
         [=](SkPoint p) { return rp.fromNorm(clampd(1 - ((p.x() - x) * side - 13) / 17, 0, 1)); });
  }
}
}  // namespace

void fieldPics(std::map<std::string, InstPic>& o) {
  for (const char* type : {"afilt", "phaser"}) {
    InstPic p{236, fieldPaint, fieldHandles};
    p.jump = InstPic::Near;
    p.told = fieldTold;
    p.move = fieldMove;
    o[type] = p;
  }
}

}  // namespace fn::dev
