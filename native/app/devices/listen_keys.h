// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Limiter's own listening keys (Ilja, 27 and 28 Dec 2026), in the strip along its foot: Match, and Dry with
// its = joined to it by a line. For listening only: the engine hears of it as a live number (`ear`, engine/core/dev_limiter.h),
// so neither the song, an export nor an undo step ever holds it.
//
//   Match    as loud as the song that came in, for as long as it is on; it says by how much
//   Dry      the song without the Limiter. While = is lit both go on and off together: when Dry goes off, the limited song first
//            comes back as loud as Dry was, so that the sound is compared, and rises after two seconds (the line runs empty)
//   =        a click breaks the line: Dry then simply switches
// Hold Dry for a quick look: it goes off again when the button is let go.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/ui/face_button.h"
#include "core/ui/view.h"

namespace fn::dev {

struct EarState {
  static constexpr double kHold = 2;  // seconds the limited song stays as loud as Dry was
  bool match = false, dry = false, tie = true;
  double until = 0;                   // window seconds: that is over then; 0 = it is not on
  int mode(double now) const { return dry ? 2 : match || now < until ? 1 : 0; }
  bool on(double now) const { return mode(now) != 0; }
};

class ListenKeys : public ui::View {
 public:
  enum Press { Match, Dry, Tie, Again };                 // Again: the engine should hear once more what is on
  explicit ListenKeys(std::function<void(Press)> press);
  void set(const EarState& s);
  void told(const std::vector<float>& report);           // the Limiter's report: its last number is what Match turns it by, dB
  void again(double seconds) { fAgain = now() + seconds; due(); }
  ui::FaceButton *match = nullptr, *dry = nullptr, *tie = nullptr;
  bool tick(double now) override;
  void wake(double now) override;
  std::string describe() const override { return "Match and Dry"; }

 private:
  class Line;
  class HoldKey;
  void due();
  void says();
  std::function<void(Press)> fPress;
  EarState fS;
  Line* fLine = nullptr;
  double fAgain = 0;
  float fDb = 0;
};

}  // namespace fn::dev
