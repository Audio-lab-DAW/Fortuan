// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: the sixteen effects on the eight dials (Ilja, 30 Dec 2026). They work on the loop's sound in the song's own beat,
// so they stay in time when the song follows the player. A dial has two: `row` 0 is the upper thin button, 1 the lower.
//   0 does nothing; Filter and Pitch do nothing in the middle. All off and rung out: not one sample is touched.
//   Vary makes no sound of its own: it is how far the free pads go from the song (Stage::reach).
// light() is the picture of an effect: how bright its button stands at a beat, 0..1. Sound and light read the same beat and steps.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace fn::perform {

enum class Macro : uint8_t { Stutter, Filter, Gate, Echo, Pump, Reverb, Slow, Reverse, Swing, Pitch, Drive, Crush, Vary, Width, Build, Freeze };
constexpr int kMacros = 16, kMacroDials = 8;
constexpr Macro macroAt(int dial, int row) { return (Macro)(dial * 2 + row); }
const char* macroName(Macro m);
bool macroMiddle(Macro m);                        // does nothing at .5 instead of 0
float macroLight(Macro m, double beat, float v);  // changes on steps of the beat, never faster than a sixteenth
int macroHalfSteps(float v);                      // Pitch: octave, fifth, fourth down .. up, so the song's key mostly stays
double macroSlice(float v);                       // Stutter: beats that repeat

class Macros {
 public:
  Macros() { for (auto& x : fAmount) x.store(.5f, std::memory_order_relaxed); }
  void make();                                    // app's thread, before the first run(): takes 13 MB, once
  // ---- any thread
  void on(Macro m, bool x) { fOn[(size_t)m].store(x, std::memory_order_relaxed); }
  bool on(Macro m) const { return fOn[(size_t)m].load(std::memory_order_relaxed); }
  void amount(Macro m, float v) { fAmount[(size_t)m].store(v < 0 ? 0 : v > 1 ? 1 : v, std::memory_order_relaxed); }
  float amount(Macro m) const { return fAmount[(size_t)m].load(std::memory_order_relaxed); }
  void clear() { for (auto& x : fOn) x.store(false, std::memory_order_relaxed); }

  // ---- the sound thread. `beat` of the first frame. Takes no memory, never waits
  // hush: all of them go out (4 ms), as if switched off
  void run(float* l, float* r, int n, double beat, double bpm, double rate, bool hush = false);
  bool hushed() const { for (float x : fWet) if (x > 0) return false; return true; }  // only tails, or nothing
  void silence();                                 // a new start: nothing of the sound before is left
  bool resting() const { return fRests; }         // the last run() left the sound as it was

 private:
  struct Two { float l = 0, r = 0; };
  Two back(double frames) const;                  // the sound so long ago, between two frames
  Two at(int64_t f) const { if (f < fKnown) return {}; const size_t k = (size_t)f & (kPast - 1); return {fPast[k * 2], fPast[k * 2 + 1]}; }
  void begin(double rate);
  static constexpr size_t kPast = 1 << 20, kEcho = 1 << 19, kRoom = 1 << 14;  // frames; 5.4 s at 192 kHz
  std::array<std::atomic<bool>, kMacros> fOn{};
  std::array<std::atomic<float>, kMacros> fAmount{};

  std::vector<float> fPast, fEcho, fRoom;
  int64_t fW = 0;                                 // the frame being written
  int64_t fKnown = 0, fClean = 0;                 // before these nothing counts: fPast; fEcho and fRoom. So nothing has to be wiped
  double fRate = 0;
  bool fRests = true;
  std::array<float, kMacros> fWet{}, fV{};        // each glides, so nothing clicks
  int64_t fCell = 0, fCell2 = 0, fCell4 = 0, fHalf = 0, fHold = 0;  // the frame at which this beat, two beats, four, the off beat, Freeze began
  double fBefore = -1;
  float fGate = 1, fPump = 1, fDelay = 0, fTail = 0;
  double fSpin = 0;                               // Pitch
  std::array<double, 4> fDriveX{};
  std::array<float, 2> fKeep{};                   // Crush
  float fKept = 1;
  struct Jump { double lag = -1, old = 0; float left = 0; };
  Jump fSwing, fSlow, fStutter;
  struct Svf { float a = 0, b = 0; };
  std::array<Svf, 2> fFilter, fRise;
  std::array<float, 2> fEchoLow{};
  std::array<float, 8> fRoomLow{};
  uint32_t fSeed = 1;
  float fNoise = 0;
};

}  // namespace fn::perform
