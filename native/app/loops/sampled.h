// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: sampled instruments of other programs: SoundFont (.sf2, .sf3) and SFZ. Each becomes zones for the Sampler
// (native/instruments/sampler.cpp says what a zone can hold). What is read and what is left out: docs/native-ui/sound-files.md.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "json.h"

namespace fn::loops {

struct SampleSound {
  std::string name;
  std::vector<float> L, R;  // R empty = mono
  double sr = 44100;
};
struct SampledZone {
  int sound = 0;
  int lo = 0, hi = 127, root = 60, vlo = 1, vhi = 127;
  int layer = 0, group = 0;       // 0 = none
  double cents = 0, perKey = 100, db = 0, pan = 0, velTrack = 1;
  int loop = 0;                   // 0 none, 1 loop, 2 until the key goes up, 3 plays whole
  double from = 0, ls = 0, le = 0;
  double env[5] = {0, 0, 0, 1, 0};  // attack, hold, decay, sustain, release
  double fc = 0, fq = 0;          // low-pass: Hz (0 = none), dB
};
struct Sampled {
  std::string name;
  std::vector<SampleSound> sounds;
  std::vector<SampledZone> zones;
  bool random = false;            // zones that take turns do so at random
  int missing = 0;                // SFZ: samples that are not there or cannot be read
  bool thinned = false;           // it was too large: some loudness steps or keys were left out
};
struct SampledPreset {
  std::string name;
  int bank = 0, program = 0;
};

bool isSampled(const std::string& path);    // .sf2 .sf3 .sfz, by its name
bool isSoundFont(const std::string& path);  // .sf2 .sf3
std::vector<SampledPreset> soundFontPresets(const std::string& path, std::string& err);  // by bank and program
bool readSoundFont(const std::string& path, size_t preset, Sampled& out, std::string& err);
bool readSfz(const std::string& path, Sampled& out, std::string& err);
fm::Value zoneValue(const SampledZone& z, const std::string& buf, const std::string& name);  // as the Sampler keeps it

}  // namespace fn::loops
