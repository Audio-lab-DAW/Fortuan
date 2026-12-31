// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: which keys and pedals are down on each input, for a MIDI system that says "some messages are lost". A release may be
// among them and nobody can say which, so all of them come up: a key that is struck again is better than one that hangs.
#pragma once
#include <cstdint>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace fn::ctl {

template <class From>
class HeldKeys {
 public:
  void see(const From& from, const std::vector<uint8_t>& b) {  // one whole message
    if (b.size() < 3) return;
    const int c = b[0] & 0xF0, ch = b[0] & 15;
    if (c == 0x90 && b[2]) fDown.insert({from, 0x80 | ch, b[1]});
    else if (c == 0x80 || c == 0x90) fDown.erase({from, 0x80 | ch, b[1]});
    else if (c == 0xB0 && b[1] == 64 && b[2]) fDown.insert({from, 0xB0 | ch, 64});
    else if (c == 0xB0 && b[1] == 64) fDown.erase({from, 0xB0 | ch, 64});
  }
  std::vector<std::pair<From, std::vector<uint8_t>>> letGo() {  // the messages that end them, keys before pedals
    std::vector<std::pair<From, std::vector<uint8_t>>> r;
    for (int pedals = 0; pedals < 2; ++pedals)
      for (auto& [from, status, key] : fDown)
        if ((status >= 0xB0) == (pedals == 1)) r.push_back({from, {(uint8_t)status, (uint8_t)key, 0}});
    fDown.clear();
    return r;
  }

 private:
  std::set<std::tuple<From, int, int>> fDown;
};

}  // namespace fn::ctl
