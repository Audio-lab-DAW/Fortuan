// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/pitch.h"

#include <algorithm>
#include <cmath>

namespace fn::singer {

namespace {
constexpr double kReach = 7;     // semitones around the notes nearby: a slide, a swing past the note, vibrato
constexpr double kNear = .12;    // seconds: a note this close counts, so that a slide between two is found
constexpr float kVoiced = .5f, kJump = .12f;  // how alike two periods are at least; what a semitone of leap from frame to frame costs
constexpr float kQuiet = .004f;  // softer than this is silence
}  // namespace

float hzOf(int cents) { return cents > 0 ? (float)(440 * std::exp2((cents - 6900) / 1200.)) : 0; }

Curve pitchOf(const std::vector<float>& x, const std::vector<Syl>& notes) {
  const int F = (int)(x.size() / soulx::kHop), n = (int)x.size();
  Curve out((size_t)F, 0);
  struct Span { double a, b; int p; };
  std::vector<Span> N;
  double t = 0;
  for (const Syl& s : notes) { if (s.pitch > 0) N.push_back({t, t + s.sec, s.pitch}); t += s.sec; }
  if (N.empty()) return out;

  // for each frame the lags that could be its period, and how alike the sound is to itself one of them later
  struct Pick { float lag, like, semi; };
  std::vector<std::vector<Pick>> all((size_t)F);
  std::vector<float> r;
  for (int f = 0; f < F; ++f) {
    const double at = (f + .5) * soulx::kHop / soulx::kRate;
    double lo = 1e9, hi = -1e9, off = 1e9;
    int close = N[0].p;
    for (const Span& s : N) {
      const double d = std::max({0., s.a - at, at - s.b});
      if (d < off) off = d, close = s.p;
      if (d <= kNear) lo = std::min(lo, (double)s.p), hi = std::max(hi, (double)s.p);
    }
    if (off > .6) continue;  // a rest
    if (hi < 0) lo = hi = close;
    const int least = std::max(12, (int)(soulx::kRate / (440 * std::exp2((hi + kReach - 69) / 12)))),
              most = (int)std::ceil(soulx::kRate / (440 * std::exp2((lo - kReach - 69) / 12))) + 1;
    const int W = std::clamp(2 * most, 480, 960), c = f * soulx::kHop + soulx::kHop / 2;
    double loud = 0;
    for (int i = std::max(0, c - W / 2); i < std::min(n, c + W / 2); ++i) loud += (double)x[(size_t)i] * x[(size_t)i];
    if (std::sqrt(loud / W) < kQuiet) continue;
    // both windows lie evenly around the frame's middle, whatever the lag is
    auto like = [&](int lag) {
      const int a = c - (W + lag) / 2;
      if (a < 0 || a + W + lag > n) return 0.f;
      const float *p = x.data() + a, *q = p + lag;
      float s = 0, pp = 0, qq = 0;
      for (int i = 0; i < W; ++i) s += p[i] * q[i], pp += p[i] * p[i], qq += q[i] * q[i];
      return s / std::sqrt(pp * qq + 1e-9f);
    };
    r.assign((size_t)(most - least + 3), 0.f);
    for (int k = 0; k < (int)r.size(); ++k) r[(size_t)k] = like(least - 1 + k);
    for (int k = 1; k + 1 < (int)r.size(); ++k) {
      const float a = r[(size_t)k - 1], b = r[(size_t)k], d = r[(size_t)k + 1];
      if (b < kVoiced || b < a || b <= d) continue;
      const float bend = a - 2 * b + d, by = bend < 0 ? std::clamp(.5f * (a - d) / bend, -.5f, .5f) : 0;
      const float lag = (float)(least - 1 + k) + by;
      all[(size_t)f].push_back({lag, b, (float)(69 + 12 * std::log2(soulx::kRate / lag / 440.))});
    }
  }
  // the way through all of them that is voiced best and leaps least
  std::vector<std::vector<int>> from((size_t)F);
  std::vector<std::vector<float>> sum((size_t)F);
  for (int f = 0; f < F; ++f) {
    const auto& P = all[(size_t)f];
    from[(size_t)f].assign(P.size(), -1);
    for (const Pick& p : P) sum[(size_t)f].push_back(p.like);
    if (!f) continue;
    for (size_t i = 0; i < P.size(); ++i) {
      float best = 0;
      for (size_t j = 0; j < all[(size_t)f - 1].size(); ++j) {
        const float v = sum[(size_t)f - 1][j] - kJump * std::fabs(P[i].semi - all[(size_t)f - 1][j].semi);
        if (from[(size_t)f][i] < 0 || v > best) best = v, from[(size_t)f][i] = (int)j;
      }
      sum[(size_t)f][i] += best;
    }
  }
  for (int f = F - 1, at = -1; f >= 0; --f) {
    const auto& P = all[(size_t)f];
    if (P.empty()) { at = -1; continue; }
    if (at < 0) at = (int)(std::max_element(sum[(size_t)f].begin(), sum[(size_t)f].end()) - sum[(size_t)f].begin());
    out[(size_t)f] = std::max(1, (int)std::lround(P[(size_t)at].semi * 100));
    at = from[(size_t)f][(size_t)at];
  }
  // a single silent frame is a slip of the measuring
  for (int f = 1; f + 1 < F; ++f) {
    int &a = out[(size_t)f - 1], &b = out[(size_t)f], &c = out[(size_t)f + 1];
    if (!b && a && c && std::abs(a - c) < 200) b = (a + c) / 2;
  }
  for (int f = 0, g = 0; f < F; f = g) {  // and so are up to 60 ms with silence around them: a breath
    for (g = f + 1; g < F && !out[(size_t)g] == !out[(size_t)f];) ++g;
    if (out[(size_t)f] && g - f <= 3) std::fill(out.begin() + f, out.begin() + g, 0);
  }
  return out;
}

}  // namespace fn::singer
