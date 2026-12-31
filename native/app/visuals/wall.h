// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Visuals in the app. The command "Visuals on Second Screen" asks the platform for a window on the other
// screen; the notes played on the Push, a keyboard or the computer's keys go to the Show, and the window asks for a picture
// only while something moves.
#pragma once
#include <string>

#include "visuals/show.h"

namespace fn {
class AppCore;
namespace visuals {

class Wall {
 public:
  explicit Wall(AppCore& app) : fApp(app) {}
  void install();           // the command and the ear on the played notes
  bool on() const { return fOn; }
  void set(bool on);        // says so when there is no second screen
  void closed() { fOn = false; }  // the platform: its screen was unplugged
  bool needsFrame(double now) const;
  void draw(SkCanvas* c, float w, float h, double now);
  Show show;

 private:
  AppCore& fApp;
  bool fOn = false;
  struct Heard { int pitch; float vel; bool drum; double age; };
  std::vector<Heard> fHeard;  // since the last picture
};

}  // namespace visuals
}  // namespace fn
