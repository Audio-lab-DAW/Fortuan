// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see fit.h.
#include "video/fit.h"

#include <algorithm>
#include <cmath>

namespace fn::video {
namespace {
double gridOf(const FitAsk& q, const Hit& h) { return q.bars && h.must && q.bar > 0 ? q.bar : 1; }
}  // namespace

FitRow fitAt(const FitAsk& q, double bpm) {
  FitRow r;
  r.bpm = bpm;
  double sum = 0, all = 0;
  for (const Hit& h : q.hits) {
    const double g = gridOf(q, h), beat = h.sec * bpm / 60, off = (beat - std::round(beat / g) * g) * 60000 / bpm;
    r.off.push_back(off);
    const double w = h.must ? 3 : 1;
    // further off than half of a second's eighth is simply off: one far moment must not outweigh all the others
    sum += w * std::min(1.0, std::fabs(off) / 120);
    all += w;
    if (h.must) { ++r.musts; r.land += std::fabs(off) <= kLands; }
  }
  r.fit = all > 0 ? 1 - sum / all : 0;
  return r;
}

std::vector<FitRow> fitTempos(const FitAsk& q, int most) {
  std::vector<FitRow> out;
  if (q.hits.empty() || !(q.hi >= q.lo) || q.lo <= 0) return out;
  // fine enough that the last moment's beat moves less than 5 ms between two steps
  double last = 1;
  for (const Hit& h : q.hits) last = std::max(last, h.sec);
  const double step = std::clamp(0.005 * q.lo / last, 0.002, 0.05);
  auto mark = [&q](double fit, double bpm) { return q.now > 0 ? fit - 0.04 * std::fabs(std::log2(bpm / q.now)) : fit; };
  std::vector<std::pair<double, double>> all;  // mark, bpm
  const int n = (int)std::floor((q.hi - q.lo) / step + 1e-9);
  all.reserve((size_t)n + 1);
  for (int i = 0; i <= n; ++i) {
    const double t = q.lo + i * step;
    all.push_back({mark(fitAt(q, t).fit, t), t});
  }
  std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first > b.first + 1e-12; });
  for (const auto& [f, t] : all) {
    if ((int)out.size() >= most) break;
    if (std::any_of(out.begin(), out.end(), [t = t](const FitRow& r) { return std::fabs(r.bpm - t) < 1.5; })) continue;
    // a number one can read, where it is as good
    double v = t;
    for (double u : {1.0, 0.1, 0.01}) {
      const double w = std::round(t / u) * u;
      if (w >= q.lo && w <= q.hi && mark(fitAt(q, w).fit, w) >= f - 0.002) { v = w; break; }
    }
    out.push_back(fitAt(q, v));
  }
  std::stable_sort(out.begin(), out.end(), [&mark](const FitRow& a, const FitRow& b) { return mark(a.fit, a.bpm) > mark(b.fit, b.bpm); });
  return out;
}

Bend bendTempo(const FitAsk& q, double bpm, double most) {
  Bend r;
  std::vector<Hit> H;
  for (const Hit& h : q.hits) if (h.must && h.sec > 1e-3) H.push_back(h);
  std::sort(H.begin(), H.end(), [](const Hit& a, const Hit& b) { return a.sec < b.sec; });
  double beat = 0, sec = 0;  // where the stretch begins
  for (const Hit& h : H) {
    const double g = gridOf(q, h), at = beat + (h.sec - sec) * bpm / 60, to = std::round(at / g) * g;
    if (std::fabs(h.sec - sec) < 1e-6) { ++r.land; continue; }  // two musts at one time
    const double v = 60 * (to - beat) / (h.sec - sec);
    if (to <= beat + 1e-9 || std::fabs(v / bpm - 1) > most) { ++r.missed; continue; }
    r.pts.push_back({beat, v, false});
    r.worst = std::max(r.worst, std::fabs(v / bpm - 1));
    ++r.land;
    beat = to;
    sec = h.sec;
  }
  if (r.pts.empty() || std::fabs(r.pts.back().bpm - bpm) > 1e-6) r.pts.push_back({beat, bpm, false});
  // the same tempo twice is one
  for (size_t i = 1; i < r.pts.size();)
    if (std::fabs(r.pts[i].bpm - r.pts[i - 1].bpm) < 1e-6) r.pts.erase(r.pts.begin() + (long)i); else ++i;
  return r;
}

}  // namespace fn::video
