// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: a second screen or a beamer. It asks once what the screen is for (Ilja's pick TV3, 27 Dec 2026): the same picture,
// or the page for the stage. In Live nothing is asked: there it does what was chosen the last time, or stays dark.
// The screens are switched by fortuan-system/screens; the stage page is a program of its own (fortuan-stage) that reads one file.
#pragma once
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace fn::os {

class System;
class FolderWatch;

class Screens {
 public:
  explicit Screens(System& s);
  ~Screens();
  void look();                                         // every round of the main loop: cheap
  void use(const std::string& what);                   // "same", "stage", "off"
  void tell(std::time_t liveSince, int setMinutes);    // for the stage page
  const std::vector<std::string>& there() const { return fThere; }

 private:
  void read();
  void ask();
  System& fSys;
  std::unique_ptr<FolderWatch> fWatch;
  std::vector<std::string> fThere;
  bool fAsk = false;                                   // came while Live was on
  std::string fTold, fSong;
  std::time_t fLive = 0;
  int fSet = 0;
  std::shared_ptr<int> fHere = std::make_shared<int>(0);
};

}  // namespace fn::os
