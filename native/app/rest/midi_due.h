// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: MIDI messages on their way to outputs, each with its moment. An output whose system sends by its own clock
// (Core MIDI, Windows MIDI Services: SyncPort::early) gets each message a little before, stamped, and it leaves on time however busy
// the computer is. For any other output the message waits here, and the thread that looks every half millisecond sends it.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "rest/rest.h"

namespace fn::rest {

using SyncPorts = std::vector<SyncPort>;

class DueMessages {
 public:
  static constexpr int64_t kLead = 20000000;   // handed over this long before: a Stop never finds much on its way
  static constexpr int64_t kEven = 1000000;    // what is stamped leaves this much later: the engine stamps a block when it begins, so its first
                                               // messages would be late by however long the thread slept, each time another bit
  static constexpr int64_t kNear = 300000;     // close enough to send
  static constexpr int64_t kBroken = 2000000000;  // a time further away is a broken stamp: at once

  void add(int64_t ns, std::vector<unsigned char> bytes) { if (fWait.size() < 8192) fWait.push_back({ns, std::move(bytes), nullptr, {}}); }
  // What is due at `now`; held: what is due goes nowhere. The number of messages that went out
  int step(int64_t now, const std::shared_ptr<const SyncPorts>& ports, bool held) {
    int out = 0;
    size_t kept = 0;
    bool wait = false;  // in order: behind one that is not near yet, none is looked at
    for (size_t k = 0; k < fWait.size(); ++k) {
      Message& m = fWait[k];
      const bool broken = m.ns >= now + kBroken;
      wait = wait || (!broken && m.ns > now + kLead);
      if (!wait && !m.ports) {
        m.ports = held ? std::make_shared<const SyncPorts>() : ports;
        for (size_t i = 0; i < m.ports->size(); ++i) {
          const SyncPort& p = (*m.ports)[i];
          if (broken || !p.early || !p.early(m.bytes.data(), (int)m.bytes.size(), m.ns + kEven)) m.late.push_back(i);
        }
        if (!m.ports->empty()) ++out;
      }
      const bool due = broken || m.ns <= now + kNear;
      if (!wait && due && !held) for (size_t i : m.late) if ((*m.ports)[i].send) (*m.ports)[i].send(m.bytes.data(), (int)m.bytes.size(), m.ns);
      if (!wait && (due || m.late.empty())) continue;
      if (kept != k) fWait[kept] = std::move(m);
      ++kept;
    }
    fWait.resize(kept);
    return out;
  }
  size_t waiting() const { return fWait.size(); }

 private:
  struct Message {
    int64_t ns = 0;
    std::vector<unsigned char> bytes;
    std::shared_ptr<const SyncPorts> ports;  // the outputs it goes to, once it was offered to them
    std::vector<size_t> late;                // those that could not take it early
  };
  std::vector<Message> fWait;
};

}  // namespace fn::rest
