// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how far each word of a second recording is from the same word of the lead, for "Line up with the lead"
// (timing/lineup_window.cpp, song/tempo_follow.cpp). Works for doubles, backing vocals, a DI and an amp: loudness, tone and
// where the sound rises are matched over time. Pure logic: no window, no song.
#pragma once
#include <vector>

#include "timing/frames.h"

namespace fn::timing {

// one place in the second recording that has a twin in the lead
struct Pull {
  double from = 0, to = 0;  // seconds, both counted from the start of the frames
  bool start = true;        // where a word starts (false: where it ends)
  enum Kind : char { Word, End, Hiss, Hit, Syllable, Note } kind = Word;  // Hiss: an S, SH, F; Hit: a T, K, P; Syllable, Note: inside a word
  bool sure = true;         // false: the two do not look alike there, worth a look
};

// lead and second (framesOf with `voice`) hold the same stretch of the song with the same hop; reach = how far apart the same word may be (seconds)
std::vector<Pull> lineUp(const Frames& lead, const Frames& second, double reach);

// the places of one voice that count, in order: where a word starts and ends, S and T, syllables, notes (frames made with `voice`)
struct Spot { int a = 0, z = 0; Pull::Kind kind = Pull::Word; };  // z: where an S ends, else a
std::vector<Spot> spotsIn(const Frames& f);

// how much the second sounds like the lead sung again once it is lined up (`pulls` of lineUp): 1 = the very same, 0 = something else
double alike(const Frames& lead, const Frames& second, const std::vector<Pull>& pulls);

// where the sound is, as [from, to) in frames: words, phrases of a guitar
std::vector<std::pair<int, int>> wordsIn(const Frames& f);

}  // namespace fn::timing
