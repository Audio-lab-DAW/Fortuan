// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Start my mix (Ilja's pick, 30 Dec 2026: "Listens and proposes EQ, level and dynamics you can accept or undo").
// Every track is measured once; what to change stands in one list, each line with a tick. "Apply" puts the ticked ones in as one
// undo step. The sums are here (no drawing), the window and the song edits in startmix.cpp.
#pragma once
#include <string>
#include <vector>

#include "rest/mixfind.h"

namespace fn {
class AppCore;
}

namespace fn::rest {

struct StartTrack {                            // what a proposal needs beside TrackInfo and the measurements
  std::string role;                            // kick snare drums bass vocal ... (ai/studio.h roleOf)
  bool compressed = false;                     // it has a compressor of its own already
};
struct Proposal {
  enum What { Level, LowCut, Dip, Comp };
  What what = Level;
  std::string track, title, why;               // the track's id
  double amount = 0, hz = 0;                   // Level: dB on the fader; Dip: dB; Comp: threshold dB
  double ratio = 0, attack = 0, release = 0;   // Comp
  std::string style;                           // Comp: its character
  bool on = true;                              // ticked
};
// `tracks` and `about` go together, one of each per track; `findings`: findAll's of the same measurements
std::vector<Proposal> startProposals(const MixSnap& m, const std::vector<TrackInfo>& tracks, const std::vector<StartTrack>& about, const std::vector<Finding>& findings);
int applyProposals(AppCore& app, const std::vector<Proposal>& list);  // the ticked ones, one undo step; how many went in
void openStartMix(AppCore& app);

}  // namespace fn::rest
