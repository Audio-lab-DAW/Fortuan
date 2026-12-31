// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the outputs mixer (Ilja, 27 Dec 2026: "a system-wide equalizer ... as if you have a virtual
// interface mixer"; docs/native-ui/own-system-outputs.md). Every sound card with its volume, mute and equalizer; Dim, Mute and
// Mono for all of them at once; places that keep the curves. The sound itself is worked on by tools/own-system/programs/
// fortuan-eq.c, in front of each card: this writes its settings files, and reads what leaves an output from a ring in memory.
// The window is os/outputs_window.cpp.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "frame/json.h"

namespace fn::ui { class Button; }
namespace fn::os {

class System;
class FolderWatch;

// one filter, as fortuan-eq.h has it: b bell, l low shelf, h high shelf
struct EqPoint { char kind = 'b'; double f = 1000, g = 0, q = 1; };
double eqDb(const EqPoint& p, double hz, double rate = 48000);  // what it does at hz

struct Curve {
  bool on = true;                 // the Equalizer button; notches count without it, or feedback would come back
  std::vector<EqPoint> points, notches;
  double db(double hz) const;
  static Curve flat();
};

struct Output {
  std::string id, name;           // the sound card's id, the name it is shown with
  bool mac = false, usb = false, eq = true, now = false;  // the MacBook's own; its sound goes through the equalizer; what plays by itself goes there
  double db = 0;                  // the volume, kLow (nothing heard) to 0
  bool web = false;               // no card: what the web browser plays, a source
};

// Finds feedback in what an output plays: one frequency that stands far above everything around it, has no overtones, stays where
// it is and does not die away.
class FeedbackEar {
 public:
  double hear(const std::vector<float>& db, double binHz, double now);  // the spectrum's dB; the frequency it is at, 0 = none
  void clear() { fHz = 0; fGood = 0; }

 private:
  double fHz = 0, fSince = 0, fDb = 0, fSeen = 0;
  int fGood = 0;
};

class Outputs {
 public:
  explicit Outputs(System& s);
  ~Outputs();
  static constexpr double kLow = -51, kDim = -20;
  static constexpr size_t kMostPoints = 12, kMostNotches = 8;
  std::function<void()> onChange;                       // the window, if it is open

  static constexpr const char* kWeb = "@web";           // no card can have this id
  const std::vector<Output>& list() const { return fList; }   // the cards only
  const Output* of(const std::string& id) const;        // also kWeb, while the browser runs
  void ask();                                           // the system's cards and volumes again
  void setVolume(const std::string& id, double db);
  bool muted(const std::string& id) const { return fMuted.count(id) > 0; }
  void setMuted(const std::string& id, bool on);
  void play(const std::string& id);                     // Fortuan plays through this one

  // for every output at once
  bool dim() const { return fDim; }
  void setDim(bool on);
  bool mono() const { return fMono; }
  void setMono(bool on);
  bool quiet() const { return fQuiet; }
  void setQuiet(bool on);

  // the curves, one for each output in each place
  const Curve& curve(const std::string& id) const;
  void setCurve(const std::string& id, Curve c, bool done = true);  // done = false: while a point is dragged, not kept yet
  bool notch(const std::string& id, double hz);
  bool locked() const;                                  // Live is on and nobody opened the lock
  bool live() const;
  void unlock(bool on);

  std::vector<std::string> places() const;
  int place() const { return fPlace; }
  void setPlace(int i);
  void addPlace(const std::string& name);               // starts with the curves of the one in use
  void renamePlace(const std::string& name);
  void removePlace();

  // while the window is open: what leaves each output
  void listen(bool on);
  struct Heard { float l = 0, r = 0; double held = 0; bool plays = false; };  // the peaks since the last look, how far the limiter held back, dB
  Heard heard(const std::string& id);
  bool spectrum(const std::string& id, std::vector<float>& db, double& binHz);  // false = nothing plays

 private:
  struct Tap;
  struct Place { std::string name; std::map<std::string, Curve> curves; };
  void take(const std::string& answer);
  void writeCurve(const std::string& id) const;
  void writeMonitor() const;
  void send(const std::string& id);
  void taps();
  void load();
  void save() const;
  void changed();
  void addTop();                                        // the button at the top of Fortuan (outputs_window.cpp)
  System& fSys;
  std::vector<Output> fList;
  mutable Output fWebOut;
  std::vector<Place> fPlaces;
  int fPlace = 0;
  std::map<std::string, double> fMuted;                 // the volume that comes back
  std::map<std::string, double> fWanted;                // volumes on their way: the newest wins
  std::map<std::string, std::unique_ptr<Tap>> fTaps;
  bool fSending = false, fListen = false, fDim = false, fMono = false, fQuiet = false, fOpen = false, fAsking = false, fAgain = false;
  std::unique_ptr<FolderWatch> fCards, fVolumes;
  ui::Button* fTop = nullptr;
  mutable double fWroteT = -1;
  std::shared_ptr<int> fHere = std::make_shared<int>(0);
};

void openOutputs(System& s);                            // open = it closes
double ringing();                                       // the feedback the window shows, Hz, 0 = none (tests)

}  // namespace fn::os
