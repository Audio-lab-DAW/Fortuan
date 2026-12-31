// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: tempos that fit a film (docs/native-ui/video.md). Film stays in seconds, music counts beats: here are the
// sums that find the tempo whose beats fall on the film's moments, and the small tempo changes that make the musts land exactly.
// Seconds are the song's (its start = 0). No song, no window: tests/video_test.cpp runs it alone.
#pragma once
#include <vector>

#include "song/tempo.h"

namespace fn::video {

struct Hit {
  double sec = 0;
  bool must = false;
};
struct FitAsk {
  std::vector<Hit> hits;
  double lo = 60, hi = 180;
  bool bars = false;                 // musts on the first beat of a bar
  double bar = 4;                    // its length in beats
  double now = 0;                    // the song's tempo: of two that fit as well, the one closer to it is better. 0 = no matter
};
struct FitRow {
  double bpm = 120;
  double fit = 0;                    // 0..1, 1 = every moment on a beat
  int musts = 0, land = 0;           // how many musts there are, and how many land
  std::vector<double> off;           // ms by hit, below 0 = the film's moment comes before the beat
};
constexpr double kLands = 30, kClose = 80;  // ms: heard as together, and nearly

FitRow fitAt(const FitAsk& q, double bpm);
std::vector<FitRow> fitTempos(const FitAsk& q, int most = 6);  // the best first, none within 1.5 BPM of a better one

// The tempo bpm with a change at the musts, so that each lands exactly. No stretch goes further than `most` from bpm; a must
// that would need more is left as it is (missed)
struct Bend {
  std::vector<song::TempoPt> pts;    // for Song::setTempoMap
  int land = 0, missed = 0;
  double worst = 0;                  // the furthest stretch, 0.03 = 3 %
};
Bend bendTempo(const FitAsk& q, double bpm, double most = 0.06);

}  // namespace fn::video
