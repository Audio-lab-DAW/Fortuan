// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the place the ear hears. The engine is ahead of it by the sound card's delay (some ms, on Bluetooth 0.2 s), so the
// playhead shows where the engine was that long ago. It looks the place up instead of counting back: a loop, a jump and a tempo change
// are then seen when they are heard.
#pragma once
#include <deque>
#include <utility>

namespace fn::ui {

class Heard {
 public:
  void clear() { fAt.clear(); }
  double at(double now, double b, double late) {
    if (late <= 0) { clear(); return b; }
    if (!fAt.empty() && now < fAt.back().first) clear();
    fAt.push_back({now, b});
    const double t = now - late;
    while (fAt.size() > 1 && fAt[1].first <= t) fAt.pop_front();
    if (fAt.size() < 2 || t <= fAt[0].first) return fAt[0].second;  // just started: it waits at the start until it sounds
    const auto [t0, b0] = fAt[0];
    const auto [t1, b1] = fAt[1];
    if (b1 < b0 || b1 - b0 > (t1 - t0) * 20) return b0;  // a jump: no place in between (20 beats a second = 1200 BPM)
    return b0 + (b1 - b0) * (t - t0) / (t1 - t0);
  }

 private:
  std::deque<std::pair<double, double>> fAt;  // when a picture was made, where the engine was
};

}  // namespace fn::ui
