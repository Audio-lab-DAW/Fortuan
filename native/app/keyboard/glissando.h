// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (Ilja's pick, 28 Dec 2026): how the window with the keys opens and closes. It comes key by key, as a hand that
// runs over them: the strip nearest to its button first, each one drops into its place and gives a little as a key does. Closing,
// they go the same way, faster.
// As the Genie it is one kept picture of the window, moved as an overlay: nothing under it is painted again.
#pragma once
#include "keyboard/genie.h"

namespace fn::ui {

class Glissando : public Genie {
 public:
  static constexpr double kOpen = 0.22, kClose = 0.13;
  Glissando() : Genie(Times{kClose, kOpen, 0}) {}
  static constexpr int kKeys = 17;
  static constexpr float kDip = 3;  // points a key goes past its place
  // a key at u (0..1 of the whole time): 0 = not there, 1 = in its place. late = 0 for the first key, 1 for the last
  static float place(float u, float late);
  void paintOverlay(SkCanvas* c, const Ctx& x) override;
  std::string describe() const override { return "glissando"; }
};

}  // namespace fn::ui
