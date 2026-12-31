// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/shape.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fn::singer {

namespace {
constexpr double kFrame = (double)soulx::kHop / soulx::kRate;
constexpr double kSlide = .25, kSettled = .2;  // seconds: how long a voice slides into a note at most; from when on it can swing
constexpr double kNoSwing = 12;                // cents: less than this is no vibrato
double at(const std::vector<std::pair<float, float>>& p, double x) {
  if (x <= p.front().first) return p.front().second;
  for (size_t i = 1; i < p.size(); ++i)
    if (x < p[i].first) return p[i - 1].second + (p[i].second - p[i - 1].second) * (x - p[i - 1].first) / std::max(1e-6f, p[i].first - p[i - 1].first);
  return p.back().second;
}
}  // namespace

std::string Shape::text() const {
  char b[64];
  std::snprintf(b, sizeof b, "|~%ld,%ld", std::lround(slide * 100), std::lround(vibrato * 100));
  std::string s = b;
  for (const auto& [x, y] : drawn) { std::snprintf(b, sizeof b, ",%ld:%ld", std::lround(x * 1000), std::lround(y * 100)); s += b; }
  return s;
}

Curve shaped(const Curve& sung, const std::vector<Shape>& shapes, const Swing& own) {
  Curve out = sung;
  for (const Shape& s : shapes) {
    const int a = std::clamp((int)std::lround(s.from / kFrame), 0, (int)sung.size()), b = std::clamp((int)std::lround(s.to / kFrame), a, (int)sung.size());
    if (!s.changes() || b - a < 2) continue;
    std::vector<double> c((size_t)(b - a));
    std::vector<int> on;  // the frames with a pitch: silent ones stay silent, they are the consonants
    for (int i = a; i < b; ++i)
      if (sung[(size_t)i] > 0) {
        on.push_back(i - a);
        c[(size_t)(i - a)] = s.drawn.empty() ? sung[(size_t)i] : s.pitch * 100 + 100 * at(s.drawn, ((i + .5) * kFrame - s.from) / (s.to - s.from));
      }
    if (on.empty()) continue;
    const double len = s.to - s.from;
    auto sec = [&](int i) { return (a + i + .5) * kFrame - s.from; };

    if (s.slide != 1) {
      const double end = std::min(kSlide, len * .5);
      std::vector<double> rest;
      for (int i : on) if (sec(i) >= end) rest.push_back(c[(size_t)i]);
      double to = s.pitch * 100;
      if (!rest.empty()) { std::nth_element(rest.begin(), rest.begin() + (long)rest.size() / 2, rest.end()); to = rest[rest.size() / 2]; }
      double most = 0;
      for (int i : on) if (sec(i) < end) most = std::max(most, std::fabs(c[(size_t)i] - to));
      const double t0 = sec(on.front());
      for (int i : on) {
        const double t = sec(i), w = std::clamp((end - t) / (end * .4), 0., 1.);
        if (w <= 0) break;
        double& y = c[(size_t)i];
        y += std::clamp(y - to, -700., 700.) * (s.slide - 1) * w;
        if (s.slide > 1 && most < 40) y -= 100 * (s.slide - 1) * std::exp(-(t - t0) / .05) * w;  // none was sung: one from below
      }
    }
    if (s.vibrato != 1 && len > kSettled) {
      // the swing is what is left without the average over one turn of it
      const int half = std::max(2, (int)std::lround(.5 / own.rate / kFrame));
      std::vector<double> calm = c;
      double sum = 0;
      int n = 0;
      for (int i : on) {
        int h = 0;
        while (h < half && i - h - 1 >= 0 && i + h + 1 < b - a && c[(size_t)(i - h - 1)] > 0 && c[(size_t)(i + h + 1)] > 0) ++h;
        double q = 0;
        for (int k = -h; k <= h; ++k) q += c[(size_t)(i + k)];
        calm[(size_t)i] = q / (2 * h + 1);
        if (sec(i) > kSettled) sum += (c[(size_t)i] - calm[(size_t)i]) * (c[(size_t)i] - calm[(size_t)i]), ++n;
      }
      const bool swings = n && std::sqrt(sum / n) >= kNoSwing;
      for (int i : on) {
        const double t = sec(i) - kSettled, w = std::clamp(t / .1, 0., 1.);
        if (w <= 0) continue;
        double& y = c[(size_t)i];
        const double q = y - calm[(size_t)i];
        if (s.vibrato < 1 || swings) y += q * (s.vibrato - 1) * w;
        else y += 100 * own.semis * (s.vibrato - 1) * w * std::sin(2 * 3.14159265358979 * own.rate * t);
      }
    }
    for (int i : on) out[(size_t)(a + i)] = std::clamp((int)std::lround(c[(size_t)i]), 2400, 9600);
  }
  return out;
}

}  // namespace fn::singer
