// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: new clips warp by themselves (Settings > Arrange, "arrange.autoWarp", Ilja, 25 Dec 2026). A loop or a song that
// comes in from a file is brought to the song's tempo with its beats on the grid; what has no steady beat stays as it is.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "loops/loop_info.h"
#include "song/song.h"

namespace fn::timing {

// the warp a recording was given before, by its sound (rest/warp_menu.cpp): c.warp, null = none kept
extern std::function<fm::Value(const float* L, size_t n)> keptWarp;

struct NewWarp {
  double bpm = 0;                  // the recording's tempo, 0 = no steady beat: leave it alone
  std::vector<song::WarpPt> pts;   // its warp markers, beats from the recording's start
  double off = 0, len = 0;         // the part the clip plays, in beats: it begins on the first beat
  bool drums = false;              // Beats keeps the hits sharp, else Complex
};
// The tempo stands in the name ("Loop 128bpm") or is heard. Half and double tempo are told apart by the song's: a 70 BPM
// beat in a song at 140 goes twice as fast on paper and sounds the same.
NewWarp fitToTempo(const float* L, const float* R, size_t n, double sr, const std::string& name, double songBpm);

// The same for a clip that was just put into the song. `steps` = how many undo steps there were before that: both are one.
// False and nothing changed when it has no steady beat. `name` = the file's name
bool warpNewClip(song::Song& s, const std::string& clipId, const float* L, const float* R, size_t n, double sr, const std::string& name, size_t steps);

// For every clip that comes in from a file. A file that says its own tempo (Acid WAV, Apple Loops) always follows the song, a single
// sound never; any other file is listened to when `autoWarp` is on. The file's cut points go to the recording (Song::setAudioCuts).
bool settleNewClip(song::Song& s, const std::string& clipId, bool autoWarp, const loops::LoopInfo* info, const float* L, const float* R, size_t n,
                   double sr, const std::string& name, size_t steps);

}  // namespace fn::timing
