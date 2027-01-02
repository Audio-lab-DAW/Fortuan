// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the picks made in the Labs, and when each click in them came, kept in a plain file that can be read without
// anyone copying it (Ilja, 1 Jan 2027). Off everywhere unless the settings folder holds a file named "lab-record". Stays on this
// computer: nothing here sends anything. docs/native-ui/lab-record.md.
#pragma once
#include <map>
#include <string>

#include "frame/store.h"

namespace fn::frame {

class LabRecord {
 public:
  LabRecord(Prefs& p, std::string settingsDir, std::string outDir);
  static std::string usualDir();  // ~/Downloads/Fortuan performance reports/Lab picks
  bool on() const { return fOn; }
  void note(const std::string& lab, const std::string& what);  // one line of clicks.jsonl, with the time to a millisecond
  void snapshot();                                              // picks.json: what is picked right now

 private:
  void changed(const std::string& id);
  Prefs& fPrefs;
  std::string fSettings, fOut;
  bool fOn = false;
  std::map<std::string, std::string> fLast;  // long values as they were, to log only what is new
};

}  // namespace fn::frame
