// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the Limiter does to the whole song (28 Dec 2026). The song as it reaches the Limiter is rendered once
// (song/limiter_scan.cpp); from then on every change of its dials is worked out here, with the engine's own device
// (engine/core/dev_limiter.h), so the picture of the song, Learn and Fix say what will be heard.
//
// The four artifacts, each measured in 48 slices of the song, out against in with the push taken out:
//   Transients   how much the loudest 5 % of the moments (3 ms) lost against the rest, dB
//   Low end      how much everything under 200 Hz lost against the rest, dB (negative)
//   Distortion   what is there that was not, against what the music hides (18 dB under it, spreading upwards), dB
//   Pumping      how much the level of the highs (over 6 kHz) moves, dB
// hurt() puts them on one scale: 1 = may be heard, 1.6 = too much.
//
// Everything here runs on a thread of its own; nothing knows the song or the screen.
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "value.h"

namespace fn::song::lim {

constexpr int kCols = 600, kSlices = 48, kKinds = 4;

struct Input {  // the song in front of the Limiter
  double sr = 48000;
  std::vector<float> L, R;
  std::vector<float> peak, low, mid, high;  // kCols: the highest sample; the shares of bass, middle and highs (0..1, together 1)
  std::vector<double> loud;                 // K-weighted energy, summed up, one per block of kStep frames
  double lufs = -120;
  double seconds() const { return sr > 0 ? (double)L.size() / sr : 0; }
};
struct Part {          // a stretch of the song with the same settings
  double a = 0, b = 0;  // seconds
  std::string id;       // its section, "" = none
  fm::Value p;          // the Limiter's dials there
};
struct Map {
  bool ok = false;
  std::array<std::vector<float>, 3> cut;               // kCols: what Level, Tips and Peaks took, dB, 0 and up
  std::vector<float> out;                              // kCols: the highest sample that came out
  std::array<std::array<float, kSlices>, kKinds> raw;  // the artifacts as measured
  double lufs = -120;
  std::vector<double> parts;                           // the loudness of every Part
};

// kind 0..3 as in the list above: 1 = may be heard, 1.6 = too much
float hurt(int kind, float raw);
struct Worst { int kind = -1, slice = 0; float v = 0; };
Worst worst(const Map& m, int kind = -1);  // of one kind, or of all

std::shared_ptr<Input> read(std::vector<float> L, std::vector<float> R, double sr);
Map run(const Input& in, const std::vector<Part>& parts, const std::atomic<bool>* stop = nullptr);

// The loudness (dB of push) that goes as far as nothing is heard to suffer, measured at the loudest places of each group.
// styles: which characters of Neutral to try (0 Clean, 1 Punch, 2 Loud); empty: the sound stays as it is.
struct Found { double gain = 0, sty = -1; };
// one answer per group: parts that share a group are learned together. No group is pushed more than 1.5 dB over the whole song's answer
std::vector<Found> learn(const Input& in, const std::vector<Part>& parts, const std::vector<int>& group, const std::vector<double>& styles, const std::atomic<bool>* stop = nullptr);
// the push of the part under a slice, turned down just far enough that the slice is clean
double fix(const Input& in, const std::vector<Part>& parts, int part, const std::atomic<bool>* stop = nullptr);

}  // namespace fn::song::lim
