// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the Limiter does to the whole song (limiter_measure.h).
#include "song/limiter_measure.h"

#include <algorithm>
#include <cmath>
#include <thread>

#include "../../dsp/al_fft.h"
#include "../../dsp/al_loudness.h"
#include "../../engine/core/dev_limiter.h"
#include "json.h"

namespace fn::song::lim {
using fm::Value;

namespace {
constexpr int kStep = 480, kBlock = 256, kFft = 2048, kHop = 1024;
constexpr double kPi = 3.14159265358979323846;
double dB(double power) { return 10 * std::log10(power + 1e-30); }
bool stopped(const std::atomic<bool>* s) { return s && *s; }
// f(0) .. f(n - 1), each on a thread of its own; one after the other in the web preview, which has none
template <class F> void sideBySide(size_t n, F f) {
#ifdef __EMSCRIPTEN__
  for (size_t i = 0; i < n; ++i) f(i);
#else
  std::vector<std::thread> th;
  for (size_t i = 0; i < n; ++i) th.emplace_back([&f, i] { f(i); });
  for (auto& t : th) t.join();
#endif
}

double gainOf(const Value& p) { const Value g = p.get("gain"); return g.isNum() ? g.num() : 0; }

// the device's settings for one part, told as for a song with several characters when it has them
al::JValue settings(const Value& p, bool both, int character) {
  Value q = fm::objWith(fm::objWithout(p, fm::key("chr")), fm::key("live"), Value::boolean(false));
  if (both) q = fm::objWith(fm::objWith(q, fm::key("both"), Value::boolean(true)), fm::key("chr"), Value::num(character));
  al::JValue v;
  std::string err;
  al::parseJson(fm::json::toText(q), v, err);
  return v;
}
int numberOf(const Value& alg) {  // the character as the engine counts them; an algorithm by others is -1
  static const char* const names[] = {"own", "velvet", "glass", "ember", "flint"};
  const std::string_view a = alg.isStr() ? alg.str() : "own";
  for (int i = 0; i < 5; ++i) if (a == names[i]) return i;
  return -1;
}

struct Run { std::vector<float> L, R; std::vector<std::array<float, 3>> cut; };  // cut: per block of kBlock frames

// the Limiter over a stretch of the song, from `lead` seconds before it. a, b: frames
Run through(const Input& in, const std::vector<Part>& parts, size_t a, size_t b, double lead, const std::atomic<bool>* stop) {
  Run o;
  if (parts.empty() || b <= a) return o;
  al::RenderContext cx;
  cx.sampleRate = in.sr;
  al::MasterLim dev(cx);
  al::NodeFloatState quiet;
  bool own = false, coloured = false;
  for (const Part& p : parts) {
    if (p.b * in.sr <= (double)a - lead * in.sr || p.a * in.sr >= (double)b) continue;
    const int c = numberOf(p.p.get("alg"));
    own = own || c <= 0;
    coloured = coloured || c > 0;
  }
  const bool both = own && coloured;
  std::vector<al::JValue> js;
  for (const Part& p : parts) {
    Value v = p.p;
    if (both) v = fm::objWith(v, fm::key("alg"), Value::str("own"));
    js.push_back(settings(v, both, std::max(0, numberOf(p.p.get("alg")))));
  }
  const size_t from = a > (size_t)(lead * in.sr) ? a - (size_t)(lead * in.sr) : 0;
  auto partAt = [&](size_t f) { const double t = (double)f / in.sr; size_t k = 0; while (k + 1 < parts.size() && parts[k + 1].a <= t + 1e-9) ++k; return k; };
  size_t now = partAt(from);
  dev.init(js[now]);
  dev.ready();
  const size_t late = (size_t)std::max(0, dev.lookAhead()), n = b - a;
  o.L.assign(n, 0);
  o.R.assign(n, 0);
  o.cut.assign(n / kBlock + 1, {0, 0, 0});
  std::vector<float> x[2], y[2];
  for (int c = 0; c < 2; ++c) { x[c].resize(kBlock); y[c].resize(kBlock); }
  uint32_t seq = dev.seq;
  for (size_t f = from; f < b + late; f += kBlock) {
    if ((f - from) / kBlock % 512 == 0 && stopped(stop)) return Run();
    if (const size_t k = partAt(f); k != now) { now = k; dev.set(js[k]); }
    for (size_t i = 0; i < (size_t)kBlock; ++i) { x[0][i] = f + i < in.L.size() ? in.L[f + i] : 0; x[1][i] = f + i < in.R.size() ? in.R[f + i] : 0; }
    dev.process(x[0].data(), x[1].data(), y[0].data(), y[1].data(), kBlock);
    const al::mlim::Work& w = dev.seq != seq ? dev.last : dev.work;
    seq = dev.seq;
    for (size_t i = 0; i < (size_t)kBlock; ++i) if (f + i >= a + late && f + i < b + late) { o.L[f + i - late - a] = y[0][i]; o.R[f + i - late - a] = y[1][i]; }
    if (f >= a + late) {
      std::array<float, 3>& c = o.cut[std::min(o.cut.size() - 1, (f - late - a) / kBlock)];
      c = {std::max(c[0], -w.level), std::max(c[1], -w.tips), std::max(c[2], -(w.peaks + w.ceil))};
    }
  }
  return o;
}

const std::vector<std::pair<int, int>>& bandsOf(double sr) {  // bins of 100 Hz up to 500, then thirds of an octave
  static thread_local std::vector<std::pair<int, int>> B;
  static thread_local double was = 0;
  if (was == sr) return B;
  was = sr;
  std::vector<double> e{0, 100, 200, 300, 400};
  for (int k = 0; k <= 16; ++k) e.push_back(500 * std::pow(2, k / 3.0));
  B.clear();
  for (size_t i = 0; i + 1 < e.size(); ++i) {
    const int lo = (int)std::ceil(e[i] * kFft / sr), hi = std::min(kFft / 2 + 1, (int)std::ceil(e[i + 1] * kFft / sr));
    if (hi > lo) B.push_back({lo, hi});
  }
  return B;
}

// the four numbers of a stretch: x what came, y what left with the push taken out again (both mono)
std::array<float, 4> artifacts(const std::vector<float>& x, const std::vector<float>& y, double sr) {
  std::array<float, 4> o{0, 0, -60, 0};
  const size_t n = std::min(x.size(), y.size());
  double all = 0;
  for (size_t i = 0; i < n; ++i) all += (double)x[i] * x[i];
  if (n < (size_t)kFft * 2 || all / (double)n < 1e-7) return o;  // (nearly) silent: nothing to spoil
  // the hits against the rest
  const size_t h = std::max<size_t>(1, (size_t)(sr * .003)), m = n / h;
  std::vector<double> qx(m), qy(m);
  for (size_t k = 0; k < m; ++k) for (size_t i = k * h; i < (k + 1) * h; ++i) { qx[k] += (double)x[i] * x[i]; qy[k] += (double)y[i] * y[i]; }
  std::vector<double> s = qx;
  std::nth_element(s.begin(), s.begin() + (long)(m * 95 / 100), s.end());
  const double top = s[m * 95 / 100];
  double hx = 0, hy = 0, bx = 0, by = 0;
  for (size_t k = 0; k < m; ++k) { bx += qx[k]; by += qy[k]; if (qx[k] > top) { hx += qx[k]; hy += qy[k]; } }
  if (hx > 0 && hy > 0) o[0] = (float)std::max(0.0, dB(hx / bx) - dB(hy / by));
  // the spectrum: the low end, and what is new
  const auto& B = bandsOf(sr);
  static thread_local al::dsp::RealFft<double> fft(kFft);
  static thread_local std::vector<double> win, in, X, Y;
  static thread_local std::vector<std::complex<double>> Z;
  if (win.empty()) {
    win.resize(kFft); in.resize(kFft); X.resize(kFft / 2 + 1); Y.resize(kFft / 2 + 1); Z.resize(kFft / 2 + 1);
    for (int i = 0; i < kFft; ++i) win[(size_t)i] = .5 - .5 * std::cos(2 * kPi * i / (kFft - 1));
  }
  std::vector<double> ex(B.size()), ey(B.size()), q(B.size()), mk(B.size()), sorted;
  double lowX = 0, lowY = 0, upX = 0, upY = 0, ratio = 0;
  size_t cells = 0;
  for (size_t at = 0; at + kFft <= n; at += kHop) {
    for (int w = 0; w < 2; ++w) {
      const std::vector<float>& v = w ? y : x;
      for (int i = 0; i < kFft; ++i) in[(size_t)i] = v[at + (size_t)i] * win[(size_t)i];
      fft.forward(in.data(), Z.data());
      std::vector<double>& to = w ? Y : X;
      for (size_t i = 0; i < to.size(); ++i) to[i] = std::norm(Z[i]);
    }
    for (size_t b = 0; b < B.size(); ++b) {
      ex[b] = ey[b] = 1e-9;
      for (int i = B[b].first; i < B[b].second; ++i) { ex[b] += X[(size_t)i]; ey[b] += Y[(size_t)i]; }
      q[b] = ey[b] / ex[b];
      const bool low = B[b].second <= (int)std::ceil(200.0 * kFft / sr);
      (low ? lowX : upX) += ex[b];
      (low ? lowY : upY) += ey[b];
      mk[b] = ey[b] * std::pow(10, -1.8);
      if (b) mk[b] = std::max(mk[b], mk[b - 1] * .1);
    }
    double sum = 0;
    for (double v : ey) sum += v;
    for (double& v : mk) v = std::max(v, sum * 1e-6);  // 60 dB under everything else nobody hears it, whatever is missing there
    sorted = q;
    std::sort(sorted.begin(), sorted.end());
    const double g = std::max(sorted[sorted.size() / 2], sorted[0]);
    for (size_t b = 0; b < B.size(); ++b) {
      double fresh = 0;
      for (int i = B[b].first; i < B[b].second; ++i) { const double d = std::sqrt(Y[(size_t)i]) - 1.12 * std::sqrt(X[(size_t)i] * g); if (d > 0) fresh += d * d; }
      ratio += fresh / mk[b];
      ++cells;
    }
  }
  if (lowX > 0 && upX > 0 && upY > 0 && lowX > 1e-3 * upX) o[1] = (float)dB(lowY / lowX / (upY / upX));
  o[2] = (float)(10 * std::log10(ratio / (double)std::max<size_t>(1, cells) + 1e-6));
  // the highs: how much their level moves, in pieces of 10 ms
  al::dsp::Biquad f[2][2];
  const double Q[2] = {.54119610, 1.3065630}, K = std::tan(kPi * 6000 / sr);
  for (auto& w : f) for (int k = 0; k < 2; ++k) {
    const double a0 = 1 + K / Q[k] + K * K;
    w[k].b0 = 1 / a0; w[k].b1 = -2 / a0; w[k].b2 = 1 / a0; w[k].a1 = 2 * (K * K - 1) / a0; w[k].a2 = (1 - K / Q[k] + K * K) / a0;
    w[k].reset();
  }
  const size_t t = std::max<size_t>(1, (size_t)(sr * .01));
  double sum = 0, sq = 0, e[2] = {0, 0};
  size_t c = 0;
  for (size_t i = 0; i < n; ++i) {
    for (int w = 0; w < 2; ++w) { const double v = f[w][1].run(f[w][0].run((w ? y : x)[i])); e[w] += v * v; }
    if ((i + 1) % t) continue;
    if (i > 2 * t && e[0] / (double)t > 1e-9) { const double d = dB(e[1] / (double)t + 1e-14) - dB(e[0] / (double)t + 1e-14); sum += d; sq += d * d; ++c; }
    e[0] = e[1] = 0;
  }
  if (c > 10) o[3] = (float)std::sqrt(std::max(0.0, sq / (double)c - sum / (double)c * sum / (double)c));
  return o;
}

// the song's own sound and what the Limiter made of it, mono, with the push of each part taken out again
void monos(const Input& in, const Run& r, const std::vector<Part>& parts, size_t a, std::vector<float>& x, std::vector<float>& y) {
  const size_t n = r.L.size();
  x.resize(n);
  y.resize(n);
  size_t k = 0;
  double g = -1;
  for (size_t i = 0; i < n; ++i) {
    if (i % 64 == 0 || g < 0) {
      const double t = (double)(a + i) / in.sr;
      while (k + 1 < parts.size() && parts[k + 1].a <= t + 1e-9) ++k;
      g = std::pow(10, -gainOf(parts[k].p) / 20);
    }
    x[i] = .5f * (in.L[a + i] + in.R[a + i]);
    y[i] = (float)(.5 * g * (r.L[i] + r.R[i]));
  }
}
double loudnessOf(const std::vector<float>& L, const std::vector<float>& R, double sr, size_t a, size_t b) {
  al::dsp::LoudnessMeter m(sr);
  b = std::min(b, L.size());
  for (size_t i = a; i < b; ++i) m.push(L[i], R[i]);
  return m.integrated();
}
}  // namespace

float hurt(int kind, float v) {
  const double h = kind == 0 ? v / .9 : kind == 1 ? -v / .8 : kind == 2 ? (v + 30) / 12 + .6 : v / 1.3;
  return (float)std::max(0.0, h);
}
Worst worst(const Map& m, int kind) {
  Worst w;
  if (!m.ok) return w;
  for (int k = 0; k < kKinds; ++k)
    for (int i = 0; i < kSlices && (kind < 0 || kind == k); ++i)
      if (const float v = hurt(k, m.raw[(size_t)k][(size_t)i]); w.kind < 0 || v > w.v) w = {k, i, v};
  return w;
}

std::shared_ptr<Input> read(std::vector<float> L, std::vector<float> R, double sr) {
  auto o = std::make_shared<Input>();
  o->sr = sr;
  o->L = std::move(L);
  o->R = R.size() == o->L.size() ? std::move(R) : o->L;
  const size_t n = o->L.size();
  o->peak.assign(kCols, 0);
  o->low = o->mid = o->high = o->peak;
  al::dsp::LoudnessMeter lm(sr);
  al::dsp::Biquad sh[2], hp[2];
  for (int c = 0; c < 2; ++c) al::dsp::kWeighting(sr, sh[c], hp[c]);
  o->loud.assign(1, 0);
  const double kl = 1 - std::exp(-2 * kPi * 200 / sr), kh = 1 - std::exp(-2 * kPi * 2500 / sr);
  double a = 0, a2 = 0, b = 0, b2 = 0, acc = 0;
  std::vector<double> e[3];
  for (auto& q : e) q.assign(kCols, 0);
  for (size_t i = 0; i < n; ++i) {
    const double l = o->L[i], r = o->R[i], x = .5 * (l + r);
    const size_t c = std::min<size_t>(kCols - 1, i * (size_t)kCols / n);
    o->peak[c] = (float)std::max<double>(o->peak[c], std::max(std::fabs(l), std::fabs(r)));
    a += kl * (x - a); a2 += kl * (a - a2);
    b += kh * (x - b); b2 += kh * (b - b2);
    const double m = b2 - a2, h = x - b2;
    e[0][c] += a2 * a2; e[1][c] += m * m * 1.6; e[2][c] += h * h * 5;  // the highs carry less energy than they are heard
    lm.push(l, r);
    const double p = hp[0].run(sh[0].run(l)), q = hp[1].run(sh[1].run(r));
    acc += p * p + q * q;
    if ((i + 1) % kStep == 0) o->loud.push_back(acc);
  }
  for (size_t c = 0; c < (size_t)kCols; ++c) {
    const double s = std::sqrt(e[0][c]) + std::sqrt(e[1][c]) + std::sqrt(e[2][c]);
    o->low[c] = s > 0 ? (float)(std::sqrt(e[0][c]) / s) : .33f;
    o->mid[c] = s > 0 ? (float)(std::sqrt(e[1][c]) / s) : .34f;
    o->high[c] = s > 0 ? (float)(std::sqrt(e[2][c]) / s) : .33f;
  }
  o->lufs = lm.integrated();
  return o;
}

Map run(const Input& in, const std::vector<Part>& parts, const std::atomic<bool>* stop) {
  Map m;
  const size_t n = in.L.size();
  if (parts.empty() || n < (size_t)(in.sr / 2)) return m;
  // the song in four stretches side by side, each a second and a half ahead of itself, so the slow stage stands where it would
  constexpr size_t kWays = 4;
  std::array<Run, kWays> r;
  const size_t each = (n / kWays / kBlock + 1) * kBlock;
  sideBySide(kWays, [&](size_t k) { r[k] = through(in, parts, std::min(n, k * each), std::min(n, (k + 1) * each), 1.5, stop); });
  if (stopped(stop)) return m;
  Run all;
  for (size_t k = 0; k < kWays; ++k) {
    all.cut.insert(all.cut.end(), r[k].cut.begin(), r[k].cut.begin() + (long)std::min(r[k].cut.size(), r[k].L.size() / kBlock));
    all.L.insert(all.L.end(), r[k].L.begin(), r[k].L.end());
    all.R.insert(all.R.end(), r[k].R.begin(), r[k].R.end());
  }
  if (all.L.size() != n) return m;
  m.out.assign(kCols, 0);
  for (size_t i = 0; i < n; ++i) { float& o = m.out[std::min<size_t>(kCols - 1, i * (size_t)kCols / n)]; o = std::max(o, std::max(std::fabs(all.L[i]), std::fabs(all.R[i]))); }
  for (int k = 0; k < 3; ++k) {
    m.cut[(size_t)k].assign(kCols, 0);
    std::vector<float> v;
    for (size_t c = 0; c < (size_t)kCols; ++c) {  // what it takes at the hits of this place: 92 % of the time it is less
      const size_t a = c * all.cut.size() / kCols, b = std::max(a + 1, (c + 1) * all.cut.size() / kCols);
      v.clear();
      for (size_t i = a; i < b && i < all.cut.size(); ++i) v.push_back(all.cut[i][(size_t)k]);
      if (v.empty()) continue;
      const size_t at = std::min(v.size() - 1, v.size() * 92 / 100);
      std::nth_element(v.begin(), v.begin() + (long)at, v.end());
      m.cut[(size_t)k][c] = v[at];
    }
  }
  std::vector<float> x, y;
  monos(in, all, parts, 0, x, y);
  sideBySide(kWays, [&](size_t w) {
    for (size_t i = w; i < (size_t)kSlices && !stopped(stop); i += kWays) {
      const size_t a = i * n / kSlices, b = (i + 1) * n / kSlices;
      const auto q = artifacts({x.begin() + (long)a, x.begin() + (long)b}, {y.begin() + (long)a, y.begin() + (long)b}, in.sr);
      for (size_t k = 0; k < (size_t)kKinds; ++k) m.raw[k][i] = q[k];
    }
  });
  m.lufs = loudnessOf(all.L, all.R, in.sr, 0, n);
  for (const Part& p : parts) m.parts.push_back(loudnessOf(all.L, all.R, in.sr, (size_t)std::max(0.0, p.a * in.sr), (size_t)std::max(0.0, p.b * in.sr)));
  m.ok = !stopped(stop);
  return m;
}

namespace {
struct Spot { size_t a = 0, b = 0; int part = 0; };
// the loudest places of these parts, five seconds each, at most `most`
std::vector<Spot> spotsOf(const Input& in, const std::vector<Part>& parts, const std::vector<int>& which, size_t most) {
  const size_t w = (size_t)(5 * in.sr / kStep), N = in.loud.size() - 1;
  struct At { double e; Spot s; };
  std::vector<At> v;
  for (int k : which) {
    const Part& p = parts[(size_t)k];
    const size_t a = std::min(N, (size_t)std::max(0.0, p.a * in.sr / kStep)), b = std::min(N, (size_t)std::max(0.0, p.b * in.sr / kStep));
    if (b < a + 20) continue;
    const size_t len = std::min(w, b - a);
    for (size_t i = a; i + len <= b; i += std::max<size_t>(1, len / 4)) v.push_back({(in.loud[i + len] - in.loud[i]) / (double)len, {i * kStep, (i + len) * kStep, k}});
  }
  std::sort(v.begin(), v.end(), [](const At& x, const At& y) { return x.e > y.e; });
  std::vector<Spot> o;
  for (const At& q : v) {
    if (o.size() >= most) break;
    if (std::none_of(o.begin(), o.end(), [&](const Spot& s) { return q.s.a < s.b && s.a < q.s.b; })) o.push_back(q.s);
  }
  return o;
}
struct Tried { float hurt = 0; double loud = -120; };
// how much these places suffer with these settings: the worst of each, the most of all
Tried tryAt(const Input& in, const std::vector<Spot>& spots, const Value& p, const std::atomic<bool>* stop) {
  std::vector<Tried> got(spots.size());
  const std::vector<Part> one{{0, in.seconds(), "", p}};
  constexpr size_t kWays = 4;
  sideBySide(std::min(kWays, spots.size()), [&](size_t w) { for (size_t i = w; i < spots.size(); i += kWays) {
    const Run r = through(in, one, spots[i].a, std::min(spots[i].b, in.L.size()), 1, stop);
    if (r.L.empty()) continue;
    std::vector<float> x, y;
    monos(in, r, one, spots[i].a, x, y);
    const auto q = artifacts(x, y, in.sr);
    for (int k = 0; k < kKinds; ++k) got[i].hurt = std::max(got[i].hurt, hurt(k, q[(size_t)k]));
    got[i].loud = loudnessOf(r.L, r.R, in.sr, 0, r.L.size());
  } });
  Tried o;
  for (const Tried& t : got) { o.hurt = std::max(o.hurt, t.hurt); o.loud = std::max(o.loud, t.loud); }
  return o;
}
// the most push that stays clean, in steps of a quarter dB
double most(const Input& in, const std::vector<Spot>& spots, const Value& p, double top, double& loud, const std::atomic<bool>* stop) {
  int lo = 0, hi = (int)std::floor(top * 4 + 1e-9);
  auto at = [&](int q) { return tryAt(in, spots, fm::objWith(p, fm::key("gain"), Value::num(q / 4.0)), stop); };
  Tried t = at(hi);
  loud = t.loud;
  if (t.hurt < 1) return hi / 4.0;
  loud = -120;
  while (hi - lo > 1 && !stopped(stop)) {
    const int m = (lo + hi) / 2;
    t = at(m);
    if (t.hurt < 1) { lo = m; loud = t.loud; } else hi = m;
  }
  return lo / 4.0;
}
}  // namespace

std::vector<Found> learn(const Input& in, const std::vector<Part>& parts, const std::vector<int>& group, const std::vector<double>& styles, const std::atomic<bool>* stop) {
  int G = 0;
  for (int g : group) G = std::max(G, g + 1);
  std::vector<Found> o((size_t)G);
  if (parts.empty() || in.loud.size() < 2) return o;
  auto styled = [](const Value& p, double s) { return s < 0 ? p : fm::objWith(p, fm::key("sty"), Value::num(s)); };
  auto best = [&](const std::vector<Spot>& S, double top) {
    Found f;
    if (S.empty()) return f;
    double was = -1e9;
    for (double s : styles.empty() ? std::vector<double>{-1} : styles) {
      double loud = -120;
      const double g = most(in, S, styled(parts[(size_t)S[0].part].p, s), top, loud, stop);
      if (loud > was + .1) { was = loud; f = {g, s}; }
    }
    return f;
  };
  auto of = [&](int g) {
    std::vector<int> k;
    for (int i = 0; i < (int)parts.size(); ++i) if (g < 0 || group[(size_t)i] == g) k.push_back(i);
    return k;
  };
  std::vector<std::vector<Spot>> S((size_t)G);
  for (int g = 0; g < G; ++g) S[(size_t)g] = spotsOf(in, parts, of(g), G > 1 ? 2 : 4);
  const double top = G > 1 ? std::min(12.0, best(spotsOf(in, parts, of(-1), 4), 12).gain + 1.5) : 12;  // quiet sections stay quiet: none is pushed far over the rest
  for (int g = 0; g < G && !stopped(stop); ++g) o[(size_t)g] = best(S[(size_t)g], top);
  // the loudest places are not always the ones that suffer first: the whole song is looked at, and what is over the line counts too
  for (int again = 0; again < 3 && !stopped(stop); ++again) {
    std::vector<Part> P = parts;
    for (size_t k = 0; k < P.size(); ++k) P[k].p = fm::objWith(styled(P[k].p, o[(size_t)group[k]].sty), fm::key("gain"), Value::num(o[(size_t)group[k]].gain));
    const Map m = run(in, P, stop);
    std::vector<char> more((size_t)G, 0);
    const size_t n = in.L.size();
    for (int i = 0; m.ok && i < kSlices; ++i) {
      float v = 0;
      for (int k = 0; k < kKinds; ++k) v = std::max(v, hurt(k, m.raw[(size_t)k][(size_t)i]));
      if (v < 1.2f) continue;
      const double t = (i + .5) / kSlices * in.seconds();
      size_t k = 0;
      while (k + 1 < P.size() && P[k + 1].a <= t) ++k;
      S[(size_t)group[k]].push_back({(size_t)i * n / kSlices, (size_t)(i + 1) * n / kSlices, (int)k});
      more[(size_t)group[k]] = 1;
    }
    bool any = false;
    for (int g = 0; g < G; ++g) {
      Found& f = o[(size_t)g];
      if (!more[(size_t)g] || f.gain <= 0) continue;
      double loud;
      f.gain = most(in, S[(size_t)g], styled(parts[(size_t)S[(size_t)g][0].part].p, f.sty), f.gain - .25, loud, stop);
      any = true;
    }
    if (!any) break;
  }
  return o;
}

double fix(const Input& in, const std::vector<Part>& parts, int part, const std::atomic<bool>* stop) {
  if (part < 0 || part >= (int)parts.size()) return 0;
  std::vector<int> which;  // the same section may come in several stretches
  for (int k = 0; k < (int)parts.size(); ++k) if (k == part || (!parts[(size_t)part].id.empty() && parts[(size_t)k].id == parts[(size_t)part].id)) which.push_back(k);
  std::vector<Spot> S = spotsOf(in, parts, which, 3);
  if (S.empty()) return gainOf(parts[(size_t)part].p);
  double loud;
  return most(in, S, parts[(size_t)part].p, std::max(0.0, gainOf(parts[(size_t)part].p)), loud, stop);
}

}  // namespace fn::song::lim
