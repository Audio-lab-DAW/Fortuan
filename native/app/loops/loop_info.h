// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what a sound file says about itself beside its sound: tempo, beats, key and cut points. Acid WAV ("acid"), markers
// and slices in WAV ("cue ") and AIFF ("MARK"), Apple Loops in AIFF ("basc") and in CAF. See docs/native-ui/sound-files.md.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fn::loops {

struct LoopInfo {
  double beats = 0;              // quarter notes in the file, 0 = not said
  double bpm = 0;                // 0 = not said
  int num = 0, den = 0;          // time signature, 0 = not said
  bool oneShot = false;          // a single sound: never stretched
  int root = -1;                 // key: 0 = C ... 11 = B, -1 = not said
  int minor = -1;                // 1 minor, 0 major, -1 = not said
  int key = -1;                  // the key that plays it at its own pitch, for a sampler
  double loopA = 0, loopB = 0;   // the part a sampler repeats, seconds; B = 0: none
  std::vector<double> cuts;      // seconds from the start, in order, without 0 and the end
  bool follows() const { return !oneShot && bpm > 0; }  // a loop that goes with the song's tempo
  bool any() const { return bpm > 0 || oneShot || root >= 0 || key >= 0 || loopB > 0 || !cuts.empty(); }
};

// reads `n` bytes at `at` into `to`; false past the end
using ReadAt = std::function<bool(uint64_t at, void* to, size_t n)>;
LoopInfo readInfo(const ReadAt& read, uint64_t size);
LoopInfo infoOf(const std::string& bytes);
LoopInfo infoOfFile(const std::string& path);

}  // namespace fn::loops
