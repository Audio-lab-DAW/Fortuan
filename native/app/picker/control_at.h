// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Tool Picker, which control stands under a point of the window, and pressing it later from a slot. For the
// Map cable (picker/edit.h). A control is named by the best word it has, in this order:
//   1  a button a view paints itself (View::actionSpots): "track:solo:@<track id>", any other "spot:<its id>"
//   2  the command of the button (View::cmd): "cmd:<id>"
//   3  a control of the bars: "bar:<id>", or the action it stands for
//   4  a knob or a fader (View::knobSpots): "knob:<parameter>"
//   5  any other button: "ui:<window>|<its words>|<number>", found again by these and pressed where it stands. It works while it
//      is on the screen, so 1 to 4 come first
#pragma once
#include <string>

#include "core/ui/view.h"
#include "ctl/model.h"
#include "frame/commands.h"

namespace fn::ui { class ArrangeScreen; }

namespace fn::picker {

struct Ground {  // what is looked through
  ui::Window* win = nullptr;
  ui::ArrangeScreen* arr = nullptr;
  frame::Registry* cmds = nullptr;
  ctl::Model* model = nullptr;
};

struct Control {
  std::string id, name;                 // "" = nothing there
  SkRect r = SkRect::MakeEmpty();       // window points
  explicit operator bool() const { return !id.empty(); }
};
Control controlAt(const Ground& g, SkPoint p, const ui::View* skip = nullptr);  // skip: a layer that lies over all of it

// "bar:", "spot:" and "ui:". pressable: it is there and nothing lies over it
bool pressable(const Ground& g, const std::string& id);
bool press(const Ground& g, const std::string& id);  // as a click on it does; false = it is not there now

}  // namespace fn::picker
