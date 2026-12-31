// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a song file -> a loop for the pads (ctl/song_pads.h): finds the speed and where bar 1 is, splits the bars that are
// wanted into drums, bass and the rest, takes the kick out of the drums, cuts everything into parts and makes the variations. The parts
// add up to the song (44.1 kHz, 16 bit) sample for sample: what is played as it was is the song itself. One steady speed is assumed.
// The same as tools/push-loop (Python), which was measured on real songs. Not real-time code: on a thread of its own.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "ai/audio.h"

namespace fn::ctl {

struct SongCut {
  std::string name;
  double start = -1;  // seconds: bar 1 of the loop is the beat nearest to it. < 0: the loudest bars
  int bars = 8;       // 4 when the song is too short
  double bpm = 0;     // 0: found
};
struct SongGrid { double bpm = 0, first = 0; int bars = 0; float steady = 0; };  // first: the sample of the loop's bar 1

// in: 44.1 kHz stereo. out: drums, bass, other, vocals, as long as `in`
using SongSplit = std::function<bool(const ai::Audio& in, std::vector<ai::Audio>& out, std::string& err)>;

double songSpeed(const std::vector<float>& mono, double rate);  // beats a minute, 70..180
bool makePadSong(const ai::Audio& song, const SongCut& cut, const std::string& folder, const SongSplit& split,
                 const std::function<void(double)>& say, const std::atomic<bool>& cancel, SongGrid& grid, std::string& err);

}  // namespace fn::ctl
