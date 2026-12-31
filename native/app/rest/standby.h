// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: makes the recordings of tracks with plug-ins that lie in the song (song/standby.cpp), one at a time and only
// while the song stands: a few seconds after the last Play, edit or selection. Play, an edit or an export stops the one being
// made. Settings > Plug-ins, "Keep a recording of plug-in tracks". It also says when a song's plug-ins are not on this computer.
#pragma once
#include <memory>
#include <set>
#include <string>

#include "core/ui/view.h"

namespace fn {
class AppCore;
}

namespace fn::rest {

class Standby : public ui::View {  // a hidden view of the window's root: its wake-ups are the only clock, and it has one only while there is something to do
 public:
  static inline double quietSec = 6;
  explicit Standby(AppCore& app);
  ~Standby() override { *fAlive = false; }
  void look();                 // somebody pressed Stop, edited, selected
  void changed();              // the switch
  void plugsChanged();         // other plug-ins are on this computer now
  int made() const { return fMade; }
  bool busy() const { return fRunning || fPending; }
  void wake(double now) override;

 private:
  bool on() const;
  void clock(double in) { wakeAt(now() + in); }
  bool step();                 // starts the next one; false = nothing left
  void tell();
  AppCore& fApp;
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
  bool fPending = false, fRunning = false, fSave = false, fAny = false;
  uint64_t fClean = 0;         // the song's keepMark while its file held all of it
  std::set<std::string> fNo;   // the ones that could not be made
  std::string fSeen, fMissing; // the song told about, and which plug-ins it lacks
  double fQuietAt = 0;
  int fMade = 0;
};

}  // namespace fn::rest
