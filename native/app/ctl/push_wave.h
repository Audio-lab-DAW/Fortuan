// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
// A sound's shape on the orange screen (Ilja, 31 Dec 2026: the most there is to see, sound told apart from silence, easy to know
// a sound by). Over USB the screen has no upper or lower half cell and no grey: only a whole cell, its left half, its right half.
// So each cell is two moments side by side, 136 across, and the height is the line count. What a moment shows was picked by
// comparing ways of drawing real songs and test sounds:
//  - its average strength, not its peak (peaks fill a loud song up to a solid block);
//  - measured against the sound's own quiet and loud moments, at least 6 dB apart, so a dense song still shows its beat;
//  - bent downwards a little, so hits stand out;
//  - silence (48 dB under the loudest peak) is a flat line, never a bar. Any sound is at least one line high.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ctl/push1.h"

namespace fn::ctl {

constexpr int kWaveMoments = 136;

// per moment 0..1, or -1 for silence. `r` may be empty (mono); `from`..`from + n` is the part shown
inline std::vector<float> waveMoments(const std::vector<std::pair<const float*, const float*>>& parts, long long n) {
  std::vector<float> rms(kWaveMoments, 0), peak(kWaveMoments, 0), out(kWaveMoments, -1);
  for (int m = 0; m < kWaveMoments; m++) {
    const long long a = n * m / kWaveMoments, b = std::max(a + 1, n * (m + 1) / kWaveMoments);
    double sum = 0;
    for (long long i = a; i < b && i < n; i++) {
      float x = 0;
      for (auto& p : parts) x += p.second ? .5f * (p.first[i] + p.second[i]) : p.first[i];
      sum += (double)x * x;
      peak[(size_t)m] = std::max(peak[(size_t)m], std::fabs(x));
    }
    rms[(size_t)m] = (float)std::sqrt(sum / (double)(b - a));
  }
  const float floor = std::max(1e-5f, *std::max_element(peak.begin(), peak.end()) * .004f);
  std::vector<float> on;
  for (int m = 0; m < kWaveMoments; m++) if (peak[(size_t)m] > floor) on.push_back(rms[(size_t)m]);
  if (on.empty()) return out;
  std::sort(on.begin(), on.end());
  const float hi = on[(on.size() - 1) * 98 / 100], lo = std::min(on[(on.size() - 1) * 8 / 100], hi * .5f);
  for (int m = 0; m < kWaveMoments; m++)
    if (peak[(size_t)m] > floor) out[(size_t)m] = std::pow(std::clamp((rms[(size_t)m] - lo) / std::max(1e-9f, hi - lo), 0.f, 1.f), 1.4f);
  return out;
}

// `rows` lines of 68 cells, the top one first. `at`: the moment that plays, a line of full height with a gap at each side; -1 none
inline std::vector<std::string> waveLines(const std::vector<float>& u, int rows, int at = -1) {
  std::vector<std::string> out((size_t)rows, std::string(68, ' '));
  if (u.size() != (size_t)kWaveMoments) return out;
  auto high = [&](int m) {
    if (at >= 0 && m == at) return rows;
    if (at >= 0 && std::abs(m - at) == 1) return 0;
    return u[(size_t)m] < 0 ? 0 : 1 + (int)std::lround(u[(size_t)m] * (float)(rows - 1));
  };
  for (int c = 0; c < 68; c++) {
    const int a = high(c * 2), b = high(c * 2 + 1);
    for (int k = 0; k < rows; k++) {  // k: from the bottom
      char& q = out[(size_t)(rows - 1 - k)][(size_t)c];
      if (a > k && b > k) q = p1::kFullGlyph;
      else if (a > k) q = p1::kHalfGlyph;
      else if (b > k) q = p1::kRightGlyph;
    }
    if (u[(size_t)c * 2] < 0 && u[(size_t)c * 2 + 1] < 0 && !a && !b) out.back()[(size_t)c] = '_';
  }
  return out;
}

}  // namespace fn::ctl
