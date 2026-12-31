// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What a plug-in that stopped looks like (engine/plug/apart.h): its device and its window turn grey, say so, and have a button
// that loads it again. Drawn once: nothing moves on it.
#pragma once
#include <functional>
#include <string>

#include "core/ui/widgets.h"

namespace fn::dev {

struct PlugDown {
  enum State { Fine, Loading, Off } state = Fine;  // Loading: it comes back by itself; Off: until a hand loads it again
  int times = 0;                                   // how often it stopped in the last 30 days
};

class PlugCover : public ui::View {
 public:
  PlugCover(std::string name, std::function<PlugDown()> down, std::function<void()> again);
  void refresh();
  ui::Button* button() const { return fAgain; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint) override { return e.button == 0; }  // nothing under it can be pressed
  std::string describe() const override { return fName + " stopped"; }

 private:
  std::string fName;
  std::function<PlugDown()> fDown;
  ui::Label *fHead = nullptr, *fLine = nullptr;
  ui::Button* fAgain = nullptr;
};

}  // namespace fn::dev
