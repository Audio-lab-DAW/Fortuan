// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the screen under the window (Ilja, 30 Dec 2026; docs/native-ui/screens.md): finds out what it is, tells the
// drawing (core/ui/screen_profile.h), and keeps what belongs to one screen: the interface size and its kind when picked by hand.
#pragma once
#include <string>

#include "core/screen_find.h"
#include "frame/store.h"

namespace fn {
class Host;
namespace ui { class Window; }
}
namespace fn::frame {
class Notices;

class Screens {
 public:
  Screens(Host& h, ui::Window& w, Prefs& p, Notices& n) : fHost(h), fWin(w), fPrefs(p), fNotes(n) {}
  static void define(Prefs& p);
  void begin();             // the settings are read: from now on a change of size or kind belongs to the screen it was made on
  void look();              // the window may be on another screen now, or this one was set differently
  void asked() { if (unknown()) { fTell = false; told(); } }  // the setup asked already: no second question
  void tellSoon() { if (fTell) tell(); }  // the small note about a screen seen for the first time, when nothing else is starting

  const ScreenInfo& info() const { return fInfo; }
  const ScreenKind& found() const { return fFound; }
  bool unknown() const { return !fInfo.id.empty() && fFound.sure != Sure::Yes && fPrefs.text("screen.kind") == "auto"; }
  bool asks() const { return !fInfo.id.empty() && fFound.sure != Sure::Yes; }  // the setup asks: the screen could not be recognised
  double normal() const;              // what a new screen gets, and "Normal" in the setup
  double natural() const;             // the size picked elsewhere made the same real size here, in a clean step
  double smallest() const;            // below this nothing can be read here: no size goes under it
  double step(double zoom) const;     // the nearest size at which eight points are a whole number of pixels
  std::string line() const;           // what it is, in words, for Settings and reports

 private:
  void changed(const std::string& id);
  void apply();
  void tell();
  void told();
  Json own(const std::string& id) const;
  void keep(const char* what, Json v);
  Host& fHost;
  ui::Window& fWin;
  Prefs& fPrefs;
  Notices& fNotes;
  ScreenInfo fInfo;
  ScreenKind fFound;
  bool fSwitching = false, fTell = false;
};

}  // namespace fn::frame
