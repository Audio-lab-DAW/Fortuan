// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: when the pointer goes out of sight, and Control twice to find it (Settings > System > Pointer look).
#pragma once

namespace fn::platform {

class PointerRest {
 public:
  void moved(double t) { fMoved = t; fTyped = false; }
  void typed() { fTyped = true; }
  // `typing`, `live`: hide then; `stage`: Live is on
  bool hidden(double t, bool typing, bool live, bool stage) const { return (typing && fTyped) || (live && stage && t - fMoved >= kStill); }
  double left(double t, bool live, bool stage) const { return live && stage && t - fMoved < kStill ? kStill - (t - fMoved) : -1; }  // seconds until it goes, -1 = nothing to wait for

 private:
  static constexpr double kStill = 3;
  double fMoved = 0;
  bool fTyped = false;
};

class ControlTwice {
 public:
  // every key, as it goes down or up; alone = no other modifier is held. true = that was the second press
  bool key(bool control, bool down, bool alone, double t) {
    if (!control || !alone) { fFirst = -1; fDown = false; return false; }
    if (down) {
      const bool two = fFirst >= 0 && t - fFirst < 0.4;
      fDown = !two;
      fSince = t;
      fFirst = -1;
      return two;
    }
    if (fDown && t - fSince < 0.3) fFirst = t;  // held longer: it was for something else
    fDown = false;
    return false;
  }

 private:
  double fFirst = -1, fSince = 0;
  bool fDown = false;
};

}  // namespace fn::platform
