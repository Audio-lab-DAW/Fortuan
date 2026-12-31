// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Smart loop (Ilja, 30 Dec 2026): the bars around the playhead that go round best, so that the place where the loop starts again
// is not heard. docs/native-ui/smart-loop.md. It only reads the song: notes, levels and the notes heard in recordings.
//
// A loop goes round unheard when what follows its end sounds like what follows its start, and what comes before the start like
// what comes before the end. SeamEar hears both in steps of 1/16 note; smartLoops() weighs that with held notes that would be
// cut, song sections, phrases and the distance to the playhead. polish() then moves both ends by milliseconds: a hit played a
// little before the bar line would sound twice, or too short.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <vector>

#include "song/tempo.h"

namespace fn::song {
class Song;
struct Peaks;

struct SmartLoopAsk {
  double beat = 0;       // the playhead
  int bars = 0;          // 0 = the length that goes round best (1, 2, 4 or 8 bars)
  bool wait = true;      // on whole bars, from the next one at the latest. false: at once, the bars just heard come again from the
                         // next beat on (the song stopped: from the beat under the playhead)
  bool playing = false;  // then the end lies a beat ahead at least
};
struct SmartLoop {
  double a = 0, b = 0;   // song beats
  int bars = 0;
  double seam = 0;       // 0..1: how alike the two ends are
  double score = 0;
};
std::vector<SmartLoop> smartLoops(const Song& s, const SmartLoopAsk& q);  // the best first; empty = no room
// the same for a sound at a known tempo whose first beat lies `lead` seconds in (Sound Lab): beats from there, 4/4
std::vector<SmartLoop> smartLoops(const std::vector<float>& L, const std::vector<float>& R, double sr, double bpm, double lead, const SmartLoopAsk& q);

class SeamEar {
 public:
  SeamEar(const Song& s, double from, double to);  // song beats
  SeamEar(const Peaks& P, double seconds, double bpm, double lead);  // one sound; P has levels, and pitches or not
  const SigMap& sigs() const { return fSigs; }
  double alike(double a, double b) const;  // 0..1, a bar behind both and a bar before them
  double cut(double a, double b) const;    // 0..1: notes held over an end that the other end does not have
  static double lengthCost(int bars) { return bars == 4 ? 0 : bars == 8 ? 0.05 : bars == 2 ? 0.07 : bars == 1 ? 0.16 : 0.12; }  // four bars unless others are clearly better
  void polish(double& a, double& b) const;

 private:
  struct Step { float level = 0, hit = 0; uint8_t pitch[12] = {}; uint64_t held[2] = {0, 0}, on[2] = {0, 0}; };
  struct Held { double s, e; int p; };
  struct Voice { bool notes = false, sound = false; float weight = 1; std::vector<Step> steps; std::vector<Held> held; };
  struct Piece { const std::vector<uint16_t>* loud; double frames, gain, start, end, step; std::vector<double> sec; };  // sec: its recording's frame at every step
  double same(double a, double b, double from, double to) const;
  double levelAt(double beat) const;  // all recordings together, finely
  double lead(double at, double most) const;    // beats: how much earlier than `at` a hit begins
  void listen(Voice& v, const Peaks& P, double start, double end, double gain, const std::function<double(double)>& secondOf);
  TempoMap fTempo;
  SigMap fSigs;
  double fFrom, fTo;
  std::vector<Voice> fVoices;
  std::vector<Piece> fPieces;
};

// the notes heard in a recording: 12 bytes (C to B) for every kPitchStep seconds. For a thread of its own
constexpr double kPitchStep = 0.1;
std::vector<uint8_t> pitchesOf(const std::vector<float>& L, const std::vector<float>& R, double sr, const std::atomic<bool>* stop = nullptr);

}  // namespace fn::song
