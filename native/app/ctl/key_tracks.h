// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: two or more MIDI keyboards, a track each (Ilja's pick, 31 Dec 2026). One keyboard alone plays the armed instruments,
// else the selected one. From the moment a second one is played, each has a track of its own:
//   - the keyboard you touch goes to the armed or selected instrument, unless another keyboard is there already;
//   - else it stays where it was, and the first time it takes the next instrument below that no keyboard has.
// So: select a track and play the keyboard that should have it. The header shows which keyboard is where.
#pragma once
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "ctl/model.h"

namespace fn::ctl {

class KeyTracks {
 public:
  // the tracks (by index) this keyboard plays if it is touched now; here: the keyboards that are connected
  std::vector<int> of(const std::string& box, const std::vector<std::string>& here, const std::vector<CTrack>& ts, int sel, bool each) const {
    std::vector<int> want, taken;
    for (int i = 0; i < (int)ts.size(); ++i) if (ts[(size_t)i].arm && ts[(size_t)i].inst) want.push_back(i);
    if (want.empty() && sel >= 0 && sel < (int)ts.size() && ts[(size_t)sel].inst) want.push_back(sel);
    if (!each) return want;
    bool alone = true;
    for (auto& b : fOrder)
      if (b != box && has(here, b)) { alone = false; if (const int t = trackOf(b, ts); t >= 0) taken.push_back(t); }
    if (alone) return want;
    const int mine = trackOf(box, ts);
    auto free = [&](int t) { return t >= 0 && !has(taken, t); };
    if (free(mine) && has(want, mine)) return {mine};
    for (int t : want) if (free(t)) return {t};
    if (free(mine)) return {mine};
    const int n = (int)ts.size(), from = !want.empty() ? want[0] : !taken.empty() ? taken[0] : 0;
    for (int k = 1; k < n; ++k) if (const int t = (from + k) % n; ts[(size_t)t].inst && free(t)) return {t};
    return want.empty() ? taken : std::vector<int>{want[0]};  // more keyboards than instruments: they share
  }
  // it was played: true when it is on another track than before, or is new
  bool touch(const std::string& box, const std::vector<int>& plays, const std::vector<CTrack>& ts) {
    const bool first = !has(fOrder, box);
    if (first) fOrder.push_back(box);
    const std::string id = plays.empty() ? "" : ts[(size_t)plays[0]].id;
    if (id.empty() || fAt[box] == id) return first;
    fAt[box] = id;
    return true;
  }
  // track id -> the numbers of its keyboards, once there are two
  std::map<std::string, std::string> marks(const std::vector<std::string>& here, const std::vector<CTrack>& ts) const {
    std::map<std::string, std::string> r;
    int n = 0;
    for (auto& b : fOrder) if (has(here, b)) {
      ++n;
      if (const int t = trackOf(b, ts); t >= 0) { std::string& m = r[ts[(size_t)t].id]; m += (m.empty() ? "" : "+") + std::to_string(n); }
    }
    if (n < 2) r.clear();
    return r;
  }
  int trackOf(const std::string& box, const std::vector<CTrack>& ts) const {
    const auto a = fAt.find(box);
    if (a != fAt.end()) for (int i = 0; i < (int)ts.size(); ++i) if (ts[(size_t)i].id == a->second && ts[(size_t)i].inst) return i;
    return -1;
  }

 private:
  template <class T> static bool has(const std::vector<T>& v, const T& x) { return std::find(v.begin(), v.end(), x) != v.end(); }
  std::vector<std::string> fOrder;          // the keyboards that have been played, the first one first
  std::map<std::string, std::string> fAt;   // keyboard -> track id
};

}  // namespace fn::ctl
