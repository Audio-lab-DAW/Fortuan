// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Mixer's level kinds LUFS fast, LUFS slow and True peak on the open Mixer (included by mixer_test.cpp; alone:
// --only loudness): the engine measures them only while they show, the bars stand where the number stands on the scale, and
// they fall to nothing after Stop.
#pragma once

#include <cmath>
#include <string>

#include "mixer_compare_checks.h"

namespace fn {

inline void mixerLoudnessChecks(MixRig& R) {
  using MO = ui::MixerOpts;
  AppCore& app = R.app;
  ui::ArrangeScreen* A = R.A;
  ui::MixerPanel* M = R.M;
  auto check = R.check;
  const MO keep = M->opts;
  auto& P = app.frame().prefs;
  const std::string was = P.text("mixer.levelShows");
  M->opts.meters = false;
  M->optsChanged();
  auto pick = [&](const char* id) { P.set("mixer.levelShows", frame::Json(std::string(id))); R.settle(0.3); };
  pick("both");
  check(!A->engine().lufsOn && !A->engine().truePeakOn, "Peak and average: the engine measures no loudness");
  A->play(0);
  pick("lufsfast");
  check(M->opts.shows == MO::kLufsFast && A->engine().lufsOn && !A->engine().truePeakOn, "LUFS fast: the engine measures the loudness of every channel, no true peak");
  R.settle(1);
  auto top = [&] {
    float most = 0;
    for (ui::MixerStrip* s : M->strips()) if (!s->hidden()) most = std::max(most, s->meterView()->given(0));
    return most;
  };
  int even = 0, uneven = 0;
  for (ui::MixerStrip* s : M->strips()) if (!s->hidden() && s->meterView()->given(0) > 0.05f) ++(s->meterView()->given(0) == s->meterView()->given(1) ? even : uneven);
  const float fast = top();
  check(fast > 0.05f && even > 0 && uneven == 0, "every channel that sounds shows one number on both bars (" + std::to_string(even) + " channels, up to " + std::to_string(fast) + ")");
  R.shot("mixer-lufs");
  pick("truepeak");
  R.settle(0.5);
  check(!A->engine().lufsOn && A->engine().truePeakOn && top() > fast, "True peak: only that is measured, and it stands higher than the loudness (" + std::to_string(top()) + ")");
  R.shot("mixer-truepeak");
  pick("lufsslow");
  R.settle(1);
  check(A->engine().lufsOn && top() > 0.05f, "LUFS slow shows the loudness too");
  app.key({true, false, Key::Space, 0});
  R.settle(5);
  check(!A->engine().playing() && top() < 0.02f, "after Stop its bars fall to nothing (" + std::to_string(top()) + ")");
  app.key({true, false, Key::Space, 0});
  M->open(false);
  R.settle(0.3);
  check(!A->engine().lufsOn && !A->engine().truePeakOn, "a closed Mixer measures nothing");
  M->open(true);
  R.settle(0.3);
  check(A->engine().lufsOn, "opened again it does");
  app.key({true, false, Key::Space, 0});
  P.set("mixer.levelShows", frame::Json(was));
  M->opts = keep;
  M->optsChanged();
  R.settle(0.5);
}

}  // namespace fn
