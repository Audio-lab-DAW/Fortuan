// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how bright the Push 1's pads are (Ilja, 25 Dec 2026: "a system that you can accurately have the right
// brightnesses, know how many steps there are"; docs/native-ui/push.md). A pad takes any colour with 8 bits a channel, but the eye
// does not see those 255 values as even steps. So the app works in 12 steps that look evenly spaced, and four names for the ones in
// use: rest, mark, info, flash. LightEye turns a step into what is sent; the light check measures it on the real pads.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fn::ctl {

// how much more light the eye needs to see a difference: a + b * light. Even steps follow from it
struct LightEye {
  double a = .8, b = .04;
  double value(double step) const;       // step 0..12 -> light 0..255
  double stepOf(double value) const;     // and back
  int steps() const;                     // how many steps can be told apart between dark and full
  bool operator==(const LightEye& o) const { return a == o.a && b == o.b; }
};
constexpr double kLightTop = 12;

struct PadLevels {                       // Ilja's pick: 3-7-10-12
  int rest = 3;                          // pads you play, lit for long
  int mark = 7;                          // the root, held, safe notes
  int info = 10;                         // pictures and numbers, up to a second
  int flash = 12;                        // a tenth of a second
};

// what a pad shows: a colour at full light, and the step it stands at. step < 0: not said (the palette decides)
struct PadLight {
  uint32_t rgb = 0;
  int8_t step = -1;
  bool operator==(const PadLight& o) const { return step == o.step && (step <= 0 || rgb == o.rgb); }
  bool operator!=(const PadLight& o) const { return !(*this == o); }
};
// what only a window can draw on a pad, the real one has just its light
struct PadFrame {
  enum Kind : uint8_t { None, Dot, Held, Home, Soon, Next } kind = None;  // plays variations; keeps one; brings the song back; its moment comes in a beat, in half a beat
  uint32_t rgb = 0;
  bool operator==(const PadFrame& o) const { return kind == o.kind && (!kind || rgb == o.rgb); }
};
uint32_t padDrive(const PadLight& p, const LightEye& eye);  // the three values sent, 0xRRGGBB, linear
uint32_t padShown(const PadLight& p);                       // what it looks like on a screen, 0xRRGGBB

// one pad's exact colour. led 0..63 = the pads from the bottom left
std::array<uint8_t, 16> padMessage(int led, uint32_t drive);
// the 24 lights of the touch strip, from the bottom: 0 dark, 1 half, 3 full. The strip has to be in its free mode
std::array<uint8_t, 16> stripMessage(const std::array<uint8_t, 24>& led);
constexpr int kStripFree = 4;

// What the 24 lights beside the strip say (0 off, 1 dim, 3 full; light 0 is the bottom one). Each kind of value looks its own
// way (Ilja, 31 Dec 2026: all of the pictures, to mean different things; pan from the middle):
//   Bar     an amount: lit from the bottom up to it
//   Level   a volume: a dim column with a bright top
//   Dot     a place on a scale (pitch bend, a filter's frequency, who leads the speed: Ilja's pick): one light, the middle faintly
//   Middle  two-sided (pan, tune): lit from the middle toward the side
enum class StripShows : uint8_t { Bar, Level, Dot, Middle };
std::array<uint8_t, 24> stripPicture(StripShows kind, float v);  // v 0..1

// The light check: two pads, press the brighter one. Every answer brings the two closer or further apart, at three lights in turn.
// After it the app knows how small a step can still be seen.
class LightCheck {
 public:
  static constexpr int kRounds = 21, kLeft = 26, kRight = 29;  // the two pads
  void start(uint32_t seed);
  bool on() const { return fOn; }
  bool done() const { return fOn && fRound >= kRounds; }
  int round() const { return fRound; }
  std::array<double, 2> lights() const;  // left and right, 0..255
  void answer(bool right);
  void stop() { fOn = false; }
  LightEye eye() const;                  // what the answers say

 private:
  void next();
  bool fOn = false, fRight = false;
  int fRound = 0;
  uint32_t fSeed = 1;
  std::array<double, 3> fGap{};          // the difference now, as a part of the light
  std::array<std::vector<double>, 3> fSeen;  // the gaps where the answers turned
  std::array<int, 3> fRow{}, fDir{};
};

}  // namespace fn::ctl
