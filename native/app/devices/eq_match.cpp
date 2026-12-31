// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Match in the Pro EQ (eq_match.h).
#include "devices/eq_match.h"

#include <algorithm>
#include <cmath>

namespace fn::dev {

MatchTone matchWant(const MatchTone& now, const MatchTone& to) {
  const double topA = *std::max_element(now.begin(), now.end()), topB = *std::max_element(to.begin(), to.end());
  std::array<bool, kMatchThirds> both{};
  double sum = 0;
  int n = 0;
  for (int k = 0; k < kMatchThirds; ++k) {
    both[(size_t)k] = now[(size_t)k] > topA - 50 && to[(size_t)k] > topB - 60;
    if (both[(size_t)k]) { sum += to[(size_t)k] - now[(size_t)k]; ++n; }
  }
  MatchTone raw{}, out{};
  if (!n) return out;
  // the middle of the difference is the difference in level; the wide middle, so that one loud end does not tilt it
  std::vector<double> d;
  for (int k = 0; k < kMatchThirds; ++k) if (both[(size_t)k]) d.push_back(to[(size_t)k] - now[(size_t)k]);
  std::sort(d.begin(), d.end());
  const double level = (d[d.size() / 2] + sum / n) / 2;
  for (int k = 0; k < kMatchThirds; ++k) raw[(size_t)k] = both[(size_t)k] ? to[(size_t)k] - now[(size_t)k] - level : 0;
  for (int k = 0; k < kMatchThirds; ++k) {  // single notes and gaps are not tone: a third takes in its neighbours
    double s = 0, w = 0;
    for (int j = -2; j <= 2; ++j) {
      const int i = k + j;
      if (i < 0 || i >= kMatchThirds || !both[(size_t)i]) continue;
      const double g = 3 - std::abs(j);
      s += g * raw[(size_t)i];
      w += g;
    }
    out[(size_t)k] = both[(size_t)k] && w > 0 ? std::clamp(s / w, -kMatchMost, kMatchMost) : 0;
  }
  return out;
}

namespace {
double off(const std::vector<Band>& b, const MatchTone& want) {
  double e = 0;
  for (int k = 0; k < kMatchThirds; ++k) {
    double y = 0;
    for (const Band& q : b) y += q.db(matchHz(k));
    e += (y - want[(size_t)k]) * (y - want[(size_t)k]);
  }
  return e;
}
// each number of each band a step up or down while that brings the curve closer, in smaller and smaller steps
void settle(std::vector<Band>& b, const MatchTone& want) {
  double e = off(b, want);
  for (double step = 1; step > .1; step *= .6)
    for (int turn = 0; turn < 6; ++turn) {
      const double was = e;
      for (Band& q : b) {
        const bool shelf = q.t != "peaking";
        auto attempt = [&](double& v, double to) {
          const double old = v;
          v = to;
          const double n = off(b, want);
          if (n < e) e = n; else v = old;
        };
        for (double s : {step, -step}) {
          attempt(q.g, std::clamp(q.g + s * 2, -kMatchMost, kMatchMost));
          attempt(q.f, std::clamp(q.f * std::pow(2, s / 2), q.t == "highshelf" ? 3000. : 30., q.t == "lowshelf" ? 300. : 16000.));
          if (!shelf) attempt(q.q, std::clamp(q.q * std::pow(2, s / 2), .4, 3.));
        }
      }
      if (was - e < 1e-3) break;
    }
}
}  // namespace

std::vector<Band> matchBands(const MatchTone& want) {
  auto end = [&](int a, int b) { double s = 0; for (int k = a; k < b; ++k) s += want[(size_t)k]; return s / (b - a); };
  std::vector<Band> out{{"lowshelf", 90, .7, end(0, 4)}, {"highshelf", 9000, .7, end(24, 28)}};
  settle(out, want);
  while ((int)out.size() < 8) {
    int at = -1;
    double most = 1;  // under one dB nobody hears it
    for (int k = 0; k < kMatchThirds; ++k) {
      double y = 0;
      for (const Band& q : out) y += q.db(matchHz(k));
      if (const double d = std::fabs(want[(size_t)k] - y); d > most) { most = d; at = k; }
    }
    if (at < 0) break;
    double y = 0;
    for (const Band& q : out) y += q.db(matchHz(at));
    out.push_back({"peaking", matchHz(at), 1.2, want[(size_t)at] - y});
    settle(out, want);
  }
  out.erase(std::remove_if(out.begin(), out.end(), [](const Band& b) { return std::fabs(b.g) < .4; }), out.end());
  std::sort(out.begin(), out.end(), [](const Band& a, const Band& b) { return a.f < b.f; });
  for (Band& b : out) {
    b.g = std::round(b.g * 10) / 10;
    b.q = std::round(b.q * 100) / 100;
    b.f = b.f < 1000 ? std::round(b.f) : std::round(b.f / 10) * 10;
  }
  return out;
}

}  // namespace fn::dev
