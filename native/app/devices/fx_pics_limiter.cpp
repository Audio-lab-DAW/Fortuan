// Fortuan Native: the picture of the Limiter's mode Master (28 Dec 2026).
// The last seconds of sound run through it. Cool is the sound that comes out, warm is what the limiter took off its top: dark
// orange the slow stage (Level), orange the clipped tips of hits (Tips), cream the fast stage (Peaks). The white line is the
// ceiling: pull it. The dot pushes the sound against it. The bar along the foot says which stage did most of the work, and
// with a character two numbers say how it treats the body and the snaps.
// The Simple Limiter has the same picture, narrower: one colour for all it takes, and no bar.
#include <algorithm>
#include <cmath>

#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr double kSecs = 6, kLo = -36, kHi = 9;
constexpr SkColor kSound = 0xff2f8cc4, kWarm[3] = {0xffb24a17, 0xffff9a3d, 0xffffe0b2}, kSnap = 0xffffe26b, kBodyInk = 0xffa9cfe8, kOnWarm = 0xff1a1408;  // colour: the sound cool, what is taken warm, in every theme (the picture is always dark)
constexpr float kFoot = 18;

struct LimWall {
  float L, R, T, B;
  double gain, ceil;
  std::string alg;
  bool one;  // the Simple Limiter: one gain, so no stages
  LimWall(const V& v, SkSize z) : L(8), R(z.width() - 8), T(26), B(z.height() - 8 - (v.d.type == "slim" ? 0 : kFoot)), gain(v("gain", 0)), ceil(v("ceil", -1)), alg(v.text("alg", "own")), one(v.d.type == "slim") {}
  float y(double db) const { return B - (B - T) * (float)clampd((db - kLo) / (kHi - kLo), 0, 1); }
  double db(float py) const { return kLo + clampd((B - py) / (B - T), 0, 1) * (kHi - kLo); }
  bool character() const { return alg == "velvet" || alg == "glass" || alg == "ember" || alg == "flint"; }
  static constexpr double kQuietSound = -20;  // the dot: where a sound at -20 dB gets to
};

struct LimPast {
  struct At { double t; float out, cut[3]; };  // the peak that came out, and what the stages took, all dB
  std::vector<At> v;  // the oldest first
};

void limPaint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const LimWall W(V{a.d, a.s}, z);
  c->drawRect(SkRect::MakeLTRB(W.L, W.T, W.R, W.B), fill(withAlpha(SK_ColorBLACK, .25f)));
  for (int db : {-30, -20, -10}) hline(c, W.y(db), W.L, W.R, stroke(white(.06f), 1));
  hline(c, W.y(W.ceil), W.L, W.R, stroke(white(.75f), 1.2f));
  text(c, a, fmt("Ceiling %.1f dB", W.ceil), W.L, 15, white(.7f), 10);
  const float b = z.height() - 8;
  if (!W.one) c->drawRect(SkRect::MakeLTRB(W.L, b - kFoot + 4, W.R, b), fill(white(.05f)));
}

void limHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& o) {
  const LimWall W(V{d, s}, z);
  const double cLo = lo(d, "ceil", -12), gHi = hi(d, "gain", 24);
  o.push_back(handle("ceil", W.R - 12, W.y(W.ceil), SK_ColorWHITE, fmt("Ceiling %.1f dB", W.ceil), {"ceil"},
                     [W, cLo](DeviceState& s, SkPoint p, SkPoint) { s.v["ceil"] = clampd(W.db(p.y()), cLo, 0); }));
  const double at = LimWall::kQuietSound;
  o.push_back(handle("gain", W.L + 12, W.y(at + W.gain), d.color, fmt("Loudness +%.1f dB", W.gain), {"gain"},
                     [W, at, gHi](DeviceState& s, SkPoint p, SkPoint) { s.v["gain"] = clampd(W.db(p.y()) - at, 0, gHi); }));
}

// the engine tells {in, out, the lowest gain, what Level, Tips, Peaks and the Ceiling took in dB, how body and snaps leave in dB}
bool limTold(const std::vector<float>& r) { return r.size() >= 9 && r[0] > kQuiet; }

void limMove(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  const LimWall W(V{a.d, a.s}, z);
  if (!a.heard->kept) a.heard->kept = std::make_shared<LimPast>();
  std::vector<LimPast::At>& v = std::static_pointer_cast<LimPast>(a.heard->kept)->v;
  const double now = a.heard->now;
  if (W.one) {
    if (v.empty() || now > v.back().t) v.push_back({now, (float)dbOf(a.heard->rep(1)), {0, (float)-dbOf(a.heard->rep(2)), 0}});
  } else if (v.empty() || now > v.back().t)
    v.push_back({now, (float)dbOf(a.heard->rep(1)), {(float)-a.heard->rep(3), (float)-a.heard->rep(4), (float)-(a.heard->rep(5) + a.heard->rep(6))}});
  size_t old = 0;
  while (old < v.size() && v[old].t < now - kSecs) ++old;
  v.erase(v.begin(), v.begin() + (long)old);
  if (v.empty()) return;
  const float perSec = (W.R - W.L) / (float)kSecs;
  double sum[3] = {};
  for (size_t i = 0; i < v.size(); ++i) {
    const LimPast::At& q = v[i];
    const float x1 = W.R - (float)(now - q.t) * perSec, x0 = i ? W.R - (float)(now - v[i - 1].t) * perSec : x1 - 2;
    if (x1 <= W.L) continue;
    const float l = std::max({W.L, x0, x1 - perSec * .2f});
    double at = q.out;
    if (at > kLo) c->drawRect(SkRect::MakeLTRB(l, W.y(at), x1 + .3f, W.B), fill(kSound));
    for (int k = 2; k >= 0; --k) {  // the fast stage took last, so its part lies nearest to what is left
      const double cut = std::max(0.f, q.cut[k]);
      sum[k] += cut;
      if (cut > .05 && at > kLo) c->drawRect(SkRect::MakeLTRB(l, W.y(at + cut), x1 + .3f, W.y(at)), fill(kWarm[k]));
      at += cut;
    }
  }
  hline(c, W.y(W.ceil), W.L, W.R, stroke(SK_ColorWHITE, 1.2f));
  const LimPast::At& n = v.back();
  text(c, a, fmt("takes %.1f dB", n.cut[0] + n.cut[1] + n.cut[2]), W.R, 15, kWarm[1], 10, 2, true);
  if (W.one) return;
  // which stage works most
  const double all = sum[0] + sum[1] + sum[2];
  const float b = z.height() - 8, t = b - kFoot + 4;
  if (all > .5) {
    static const char* const kNames[3] = {"Level", "Tips", "Peaks"};
    float x = W.L;
    for (int k = 0; k < 3; ++k) {
      const float w = (W.R - W.L) * (float)(sum[k] / all);
      c->drawRect(SkRect::MakeLTRB(x, t, x + w, b), fill(kWarm[k]));
      if (w > 44) text(c, a, kNames[k], x + 5, b - 3.5f, k ? kOnWarm : SK_ColorWHITE, 9.5f, 0, true);
      x += w;
    }
  }
  if (W.character()) {
    text(c, a, fmt("Body %+.1f", a.heard->rep(7)), W.L + 96, 15, kBodyInk, 10, 0, true);
    text(c, a, fmt("Snap %+.1f dB", a.heard->rep(8)), W.L + 152, 15, kSnap, 10, 0, true);
  }
}
}  // namespace

void limiterPics(std::map<std::string, InstPic>& o) {
  InstPic p{300, limPaint, limHandles};
  p.jump = InstPic::Near;
  p.told = limTold;
  p.move = limMove;
  o["mlim"] = p;
  p.told = [](const std::vector<float>& r) { return r.size() >= 3 && r[0] > kQuiet; };
  p.width = 230;
  o["slim"] = p;
}
}  // namespace fn::dev
