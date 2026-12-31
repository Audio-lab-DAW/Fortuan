// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/graft.h"

#include <algorithm>
#include <cmath>

namespace fn::singer {

namespace {
constexpr int kChange = 8;                          // cents: less than this is not a change
constexpr int kFade = soulx::kRate * 12 / 1000, kReach = soulx::kRate * 12 / 100, kApart = soulx::kRate / 4;  // samples: 12 ms; how far from the change it looks; two changes closer than this are one
}  // namespace

std::vector<float> graft(const std::vector<float>& x, const std::vector<float>& sung, const Curve& was, const Curve& now) {
  const int n = (int)std::min(x.size(), sung.size());
  // sung along a pitch it comes out about 1 dB louder: as loud as the free one, by what is the same in both
  double xx = 0, yy = 0;
  for (int f = 0; f < (int)std::min(was.size(), now.size()); ++f)
    if (std::abs(was[(size_t)f] - now[(size_t)f]) <= kChange)
      for (int i = f * soulx::kHop; i < std::min(n, (f + 1) * soulx::kHop); ++i) xx += x[(size_t)i] * x[(size_t)i], yy += sung[(size_t)i] * sung[(size_t)i];
  const float g = yy > 1e-3 && xx > 1e-3 ? (float)std::clamp(std::sqrt(xx / yy), .6, 1.4) : 1;
  std::vector<float> y(sung.begin(), sung.begin() + n);
  float top = 0;
  for (float& v : y) v *= g, top = std::max(top, std::fabs(v));
  if (top > .97f) for (float& v : y) v *= .97f / top;  // the file has room for this much; what is not changed must not get softer for it
  std::vector<std::pair<int, int>> parts;
  for (int f = 0; f < (int)std::min(was.size(), now.size()); ++f) {
    if (std::abs(was[(size_t)f] - now[(size_t)f]) <= kChange) continue;
    const int a = f * soulx::kHop, b = a + soulx::kHop;
    if (!parts.empty() && a - parts.back().second < kApart) parts.back().second = b;
    else parts.push_back({a, b});
  }
  // the best place to go over between two samples: the least that is heard of it. Alike: x and y add up; silent: nothing to hear
  auto place = [&](int lo, int hi, int want) {
    lo = std::max(lo, kFade), hi = std::min(hi, n - kFade);
    int best = std::clamp(want, std::min(kFade, n), std::max(kFade, n - kFade));
    double least = 1e18;
    for (int c = lo; c <= hi; c += 12) {
      double d = 0, e = 0;
      for (int i = c - kFade; i < c + kFade; i += 2) d += (x[(size_t)i] - y[(size_t)i]) * (x[(size_t)i] - y[(size_t)i]), e += x[(size_t)i] * x[(size_t)i] + y[(size_t)i] * y[(size_t)i];
      const double cost = std::sqrt(d) * (.3 + d / (e + 1e-6)) + 1e-3 * std::abs(c - want) / kReach;
      if (cost < least) least = cost, best = c;
    }
    return best;
  };
  std::vector<float> o(x.begin(), x.begin() + n);
  int free = 0;
  for (size_t p = 0; p < parts.size(); ++p) {
    const auto [a, b] = parts[p];
    const int next = p + 1 < parts.size() ? (b + parts[p + 1].first) / 2 : n;
    const int in = place(std::max(free, a - kReach), a, a), out = std::max(in + 2 * kFade, place(b, std::min(next, b + kReach), b));
    free = out;
    for (int i = std::max(0, in - kFade); i < std::min(n, out + kFade); ++i) {
      const float u = std::clamp((float)(i - (in - kFade)) / (2 * kFade), 0.f, 1.f), v = std::clamp((float)(out + kFade - i) / (2 * kFade), 0.f, 1.f), w = std::min(u, v);
      o[(size_t)i] = x[(size_t)i] * (1 - w) + y[(size_t)i] * w;
    }
  }
  return o;
}

}  // namespace fn::singer
