// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (Ilja's pick, 27 Dec 2026): how the Mixer opens and closes. Every channel comes up from the transport bar as one
// strip, the one nearest to the button first, brakes hard and lands with a tiny push; closing, they drop the other way round.
// As the Genie it is one kept picture of the window, moved as an overlay: nothing under it is painted again.
#pragma once
#include <utility>
#include <vector>

#include "keyboard/genie.h"

namespace fn::ui {

class ChannelsRise : public Genie {
 public:
  ChannelsRise() : Genie(Times{0.085, 0.09, 0}) {}
  using Cut = std::pair<float, float>;  // a channel's left and right edge, window points
  std::vector<Cut> cuts;                // side by side over the whole window; set before start()
  // where channel k stands at u (0..1 of the whole time): 0 = under the bar, 1 = in its place, a little over 1 = the push.
  // away = 0 for the channel nearest to the button, 1 for the farthest
  static float place(float u, float away, bool in);
  void paintOverlay(SkCanvas* c, const Ctx& x) override;
  std::string describe() const override { return "channels rise"; }
};

}  // namespace fn::ui
