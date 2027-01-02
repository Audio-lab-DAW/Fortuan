// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Energy saver (Settings > Performance): is it saving now, why, and what each part of the app then does. Only logic, no
// window: AppCore feeds it (core/energy_app.cpp) and applyRates() reads it. Nothing else asks for the battery; a new feature
// that costs energy asks this class (docs/native-ui/energy-saver.md).
#pragma once
#include <functional>
#include <string>

namespace fn {

class Energy {
 public:
  enum class Mode { Off, Auto, On };
  static Mode modeOf(const std::string& s) { return s == "auto" ? Mode::Auto : s == "on" ? Mode::On : Mode::Off; }

  // the tick boxes under the switch, one part each
  struct Parts {
    bool frames = true, meters = true, look = true, motion = true, engineRest = true, jobs = true, lowBattery = true, sign = true;
  };
  // what the computer says: 1 / 0, -1 = unknown; percent 0..100, -1 = unknown or no battery
  struct Power {
    int battery = -1, percent = -1, low = -1;
    bool operator==(const Power&) const = default;
  };

  static constexpr double kFrames = 30, kTouched = 60, kTouchFor = 1.5;  // frames a second; and for so long after an input
  static constexpr double kMeters = 15, kMetersLow = 10, kBehind = 8;    // levels and moving pictures a second
  static constexpr int kLow = 20;                                       // under so many percent it gets stronger
  static constexpr int kWarn = 10, kWarnAgain = 15;                     // here it warns once; and again only after it rose above this
  static constexpr double kSettle = 2;                                  // a change that lasts shorter is not told

  Energy();
  std::function<double()> clock;  // seconds that always run on (tests set their own)

  // ---- what comes in
  void set(Mode m, const Parts& p);  // the settings
  void power(const Power& p);        // the computer said something new, or the same again
  void touched() { fTouched = clock(); }
  void pause(bool on);               // the leaf's click: full speed until it is plugged in again

  // ---- is it saving
  Mode mode() const { return fMode; }
  const Power& power() const { return fPower; }
  bool wanted() const;                                  // it would save now, paused or not
  bool paused() const { return fPaused; }
  bool active() const { return !fPaused && wanted(); }  // it saves now
  bool strong() const;                                  // a low battery: stronger
  std::string reason() const;                           // why it saves, or why not: "on battery", "plugged in"
  std::string state() const;                            // the whole line: "On: on battery, 64 %", "Paused until plugged in"
  std::string tip() const;                              // the leaf's tooltip: why it saves, and what a click does

  // ---- what each part does now
  double frames() const;  // real pictures a second at most (moving lines over them go at the screen's rate); 0 = no limit
  double meters() const;  // levels, moving pictures and histories a second at most; 0 = no limit
  bool plain() const { return active() && fParts.look; }             // no blurred glass, no soft shadows
  bool lightest() const { return strong() && fParts.look; }          // all that "Lightest look" does
  bool still() const { return active() && fParts.motion; }           // what moves only to be pretty stands
  bool restsBehind() const { return active(); }                      // behind another app everything rests
  bool engineRests() const { return active() && fParts.engineRest; }  // the engine sleeps while the song stands and nothing sounds
  bool jobsWait() const { return active() && fParts.jobs; }           // background work nobody asked for just now waits
  bool sign() const { return wanted() && fParts.sign; }              // the leaf in the top bar; dimmed while paused()

  // ---- the battery is nearly empty: once a discharge, also while the saver is paused. Belongs to "Stronger under 20 %"
  bool mayWarn() const { return fMode != Mode::Off && fParts.lowBattery; }  // the battery's level matters
  bool warns() const { return mayWarn() && !fWarned && fPower.battery == 1 && fPower.percent >= 0 && fPower.percent <= kWarn; }
  void warned() { fWarned = true; }

  // ---- the small notice when it turns on or off by itself
  double noticeIn() const;  // seconds until there may be something to say, -1 = nothing waits
  std::string notice();     // the text once it is due, "" = nothing to say

 private:
  void byHand();   // what changed now was the user: no notice
  void byItself();
  std::string detail() const;  // the reason with the battery's level

  Mode fMode = Mode::Off;
  Parts fParts;
  Power fPower;
  bool fPaused = false, fHeard = false, fTold = false, fWarned = false;
  double fTouched = -1e9, fDue = -1;
};

}  // namespace fn
