// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the app hears in a piece of audio, in one place (Fortuan Ears, docs/native-ui/ears.md). The numbers
// are measured (measure.h, listen.h). What it sounds like comes from the sound search model (LAION CLAP, on this computer),
// which compares the audio with a list of words; without the model only the numbers are given. Nothing is downloaded here.
// Job threads only: it blocks.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "ai/audio.h"
#include "ai/listen.h"
#include "ai/measure.h"

namespace fn::smp { class SoundModel; }

namespace fn::ai {

struct Ears {
  Heard level;                                  // loudness, tone, stereo
  SampleInfo info;                              // key, sound words
  std::vector<std::string> what, style, feel;   // from the model, closest first; empty without it
  bool brief = false;                           // under 400 ms: no loudness to speak of
  bool silent() const { return brief ? level.rms < -60 : level.silent(); }
};

// `m` must be ready(); false = it could not say (err), and `e` keeps what it had
bool judgeSound(smp::SoundModel& m, const Audio& a, const std::function<bool()>& stop, Ears& e, std::string& err);
Ears listenTo(const Audio& a, const std::string& name);  // the measured part
// plain sentences; `song` = it is a whole song or part of one (style is only said then), bpm 0 = not said,
// bpmTo = the tempo at the end when it changes on the way
std::string describeEars(const Ears& e, bool song, double bpm, double bpmTo = 0);

}  // namespace fn::ai
