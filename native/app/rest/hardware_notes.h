// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#pragma once
#include <algorithm>
#include <map>
#include <set>

#include "song/engine.h"

namespace fn::rest {

struct HardwarePort {
  std::function<void(const unsigned char*, int)> send;
  std::function<bool(const unsigned char*, int, int64_t)> early = nullptr;
};
using HardwarePorts = std::map<std::string, HardwarePort>;

// Only the MIDI sender's thread uses this state. Keep one release per missing port, channel and key.
class HardwareDelivery {
 public:
  bool waiting() const { return !fReleases.empty(); }

  void send(std::vector<song::Engine::HardwareNote>& wait, const HardwarePorts& ports, int64_t now) {
    std::erase_if(fReleases, [&](const auto& entry) {
      const auto to = ports.find(entry.first);
      if (to == ports.end()) return false;
      for (const auto& [status, pitch] : entry.second) {
        const unsigned char message[]{status, pitch, 0};
        to->second.send(message, 3);
      }
      return true;
    });

    std::vector<std::string> behind;
    std::erase_if(wait, [&](const song::Engine::HardwareNote& n) {
      if (std::find(behind.begin(), behind.end(), n.port) != behind.end()) return false;
      const bool due = n.ns <= now + 200000 || n.ns >= now + 2000000000LL;
      const auto to = ports.find(n.port);
      const int len = (n.b[0] & 0xe0) == 0xc0 ? 2 : 3;  // program and pressure are two bytes long
      if (to != ports.end() && n.ns > now && n.ns < now + 20000000LL && to->second.early && to->second.early(n.b, len, n.ns))
        return true;
      if (!due) { behind.push_back(n.port); return false; }
      if (to != ports.end()) to->second.send(n.b, len);
      else if ((n.b[0] & 0xf0) == 0x80 || ((n.b[0] & 0xf0) == 0x90 && n.b[2] == 0))
        fReleases[n.port].emplace((unsigned char)(0x80 | (n.b[0] & 15)), n.b[1]);
      return true;
    });
  }

 private:
  std::map<std::string, std::set<std::pair<unsigned char, unsigned char>>> fReleases;
};

}  // namespace fn::rest
