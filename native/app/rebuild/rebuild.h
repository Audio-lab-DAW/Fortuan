// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Rebuild a Song from its audio (Ilja, 30 Dec 2026). A finished song comes in, a song with its structure
// comes out: tempo, bar lines, sections, one track per sound, the notes on instruments. It is exact from the first run: a
// Rest track holds whatever the other tracks do not, so the tracks add up to the file sample for sample. What instruments
// and effects take over later only moves sound out of the audio tracks, never out of the song. docs/native-ui/rebuild.md.
// Pure logic: no app, no song, no files (tests/rebuild_test.cpp scores it against songs whose truth is known).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ai/audio.h"
#include "rest/audio_notes.h"

namespace fn::rebuild {

struct Part {
  std::string key;  // "vocals" "drums" "bass" "guitar" "piano" "horns" "other" "low" "rest" (lower case, or a splitter's own name)
  std::string name;
  uint32_t color = 0;  // ARGB
  ai::Audio audio;
};

struct Section {
  std::string name;
  int bar = 0, bars = 0;
};

struct Notes {
  std::string name, inst;  // track name, instrument id of the catalogue
  std::vector<rest::HeardNote> notes;  // beats from the song's start (the padded one)
};

// The drums as a device: every kind of hit cut out of the song itself, on a pad of the Drum kit. A kick with a hat on
// top of it is a kind of its own, so that no sound is played twice.
struct Pad {
  std::string name;
  ai::Audio shot;  // what the pad plays, at the level of the loudest hit of its kind
};
struct Kit {
  std::vector<Pad> pads;               // pad i answers note 36 + i
  std::vector<rest::HeardNote> notes;  // beats from the song's start (the padded one)
  double closeness = 0;                // 0..1: how near the pads, played by the notes, come to the drum part
};
// drums: the drum part (pad included). heard: its hits as read (beats), the pitch says kick, snare or hat.
Kit drumKit(const ai::Audio& drums, const std::vector<rest::HeardNote>& heard, double bpm);
// 0..1: how alike two sounds are in loudness over time, in low, middle and high (10 ms steps).
double closeness(const ai::Audio& a, const ai::Audio& b);

struct Plan {
  double bpm = 120;
  size_t pad = 0;   // frames of silence in front, so that the first downbeat stands on a bar line
  size_t frames = 0;  // of every part, pad included
  int bars = 0;
  std::vector<Part> parts;  // audio tracks, the Rest last; all `frames` long, on the 24-bit grid
  std::vector<Section> sections;
  std::vector<Notes> notes;
  Kit kit;  // empty without a drum part
  // filled by build(): the ids of the tracks it made, so that later work never touches a track the user made or another song
  mutable std::string drumTrack, kitTrack;
  mutable std::vector<std::string> noteTracks;  // as `notes`
};

// Every sample on the 24-bit grid (what a 16 or 24-bit file holds anyway), so that sums in the engine are exact.
void toGrid(ai::Audio& a);
// What `song` has and the parts do not, sample for sample: song == sum(parts) + rest, exactly. Parts are put on the grid and
// cut or filled to the song's length; where their sum is so far off that no rest can hold the difference, they give way.
Part restOf(const ai::Audio& song, std::vector<Part>& parts);
// How many samples of the sum of the parts differ from the song (pad frames in front of the parts are passed over).
size_t differences(const ai::Audio& song, const std::vector<Part>& parts, size_t pad);

// Tempo and the first downbeat (seconds, under one bar), heard on `beat` (the drums when there are any, else the song).
void findGrid(const std::vector<float>& beat, double sr, double& bpm, double& downbeat);
// lead: bars in front of the first downbeat; sections change in fours from there.
std::vector<Section> findSections(const std::vector<Part>& parts, double sr, double bpm, size_t frames, int lead = 0);

// The whole work. `parts`: a split of `song` at the song's rate (may be empty: then the Rest is the song). silent: parts
// quieter than this (dB) get no track, their sound stays in the Rest.
Plan plan(const ai::Audio& song, std::vector<Part> parts, double silentDb = -66);

}  // namespace fn::rebuild
