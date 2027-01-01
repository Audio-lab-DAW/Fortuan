// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: help for who builds a device (Ilja's pick HP3): wishes ("Dirtier") that add real modules one can see and
// change, with a dial on the front, and the axolotl's first steps, one at a time, ticked off when they are done. It looks
// only when the patch changed and has no timer.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "devices/grid_steps.h"

namespace fn::dev {
namespace grid {

struct Wish {
  const char* id;
  const char* name;
  const char* tip;
  bool notes = false;  // for note effects; else for instruments and effects
  bool fits(Make m) const { return notes == (m == Make::Notes); }
};
const std::vector<Wish>& wishes();
// does it to the patch; what happened, in one short line. "": not possible (no Output). Asked again: more of the same
std::string grant(Patch& p, const std::string& id);

// the first steps, in their order; done ones are kept as letters ("hd")
struct FirstStep { char id; const char* text; };
const std::vector<FirstStep>& firstSteps();

}  // namespace grid

class HelpBar : public ui::View {
 public:
  explicit HelpBar(GridHost host);
  std::function<void()> onEdited;
  void saw(const std::string& key);        // the patch was changed by hand; key as in GridHost::edit
  void did(char step);
  void look();                             // reads the patch: a name, a dial on the front, a new module
  bool guiding() const { return fGuide; }
  void guide(bool on);                     // the steps from the start, or none
  const std::string& says() const { return fSays; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  std::string describe() const override { return "device help"; }

 private:
  void build();                            // the steps; the wishes stay as they are
  void say(const std::string& s);
  void keep();
  void wish(const std::string& id);
  GridHost fHost;
  std::string fDone, fSays;
  bool fGuide = true;
  ui::View* fSteps = nullptr;
  ui::Label* fText = nullptr;
  size_t fMods = 0;                        // modules when it was last looked at
};

}  // namespace fn::dev
