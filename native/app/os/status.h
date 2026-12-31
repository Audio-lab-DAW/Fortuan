// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: battery and clock at the right end of the top bar, where a desktop would have them (Ilja's pick ST3, 27 Dec 2026).
// While Live is on: how long you have been playing, against the set's length (Settings > System > Computer, or a click).
// Looked at once a minute, by a thread that sleeps until then: no frame is drawn unless a word changes.
#pragma once
#include <ctime>
#include <memory>
#include <string>

namespace fn::os {

class System;

struct Battery {
  bool there = false, charging = false, plugged = false;
  int percent = 0;
  int minutes = -1;   // until empty, or full while it charges; -1 = not known yet
};
Battery readBattery(const std::string& dir = {});   // "" = /sys/class/power_supply (FORTUAN_OS_POWER in tests)
std::string inHours(int minutes);                   // "2 h 5 min"
std::string setText(int minutes, int length);       // "12 min", "12 / 45 min", "45 min, 3 over"

class Status {
 public:
  explicit Status(System& s);
  ~Status();
  void look();                 // Live began or ended
  void minute(std::time_t now);

 private:
  struct Parts;
  System& fSys;
  std::unique_ptr<Parts> fP;
};

}  // namespace fn::os
