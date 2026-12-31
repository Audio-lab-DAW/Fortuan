// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the quick settings of a Vocal channel (docs/native-ui/vocals.md): six dials, a chip for each singer and the way
// to the Vocal window. One drawing for both places in the Mixer: the opened channel (open_strip.cpp) and the Stage view's panel
// (stage_panel.cpp). It keeps rectangles only; the view that shows it has the hand and the dials turn as knobs of the song
// (ArrangeScreen::turnKnob), so a lane, a modulator or a controller has its say.
#pragma once
#include <string>
#include <vector>

#include "core/ui/view.h"
#include "song/vocals.h"

namespace fn::ui {

class ArrangeScreen;
class Lit;

struct VocalQuick {
  static constexpr int kDials = 6, kLeast = 4;  // kLeast: the smallest of the sizes (0 = everything)
  enum What { Nothing, Dial, Chip, Edit };
  struct At { What what = Nothing; int i = -1; bool operator==(const At& o) const { return what == o.what && i == o.i; } };

  static bool vocal(const song::Song& s, int track);          // is this track's instrument a Vocal
  static std::string pid(const song::Song& s, int track, int k);  // the knob the k-th dial turns
  static const char* tip(int k);
  // Width (percent) and Distance (0..1) as they are heard now, with their lanes and modulators; true = one of them may move
  static bool spread(const ArrangeScreen* A, const song::Song& s, int track, double& width, double& back);

  // size 0 shows everything; each further one leaves something out for a low place: chips, then the second row of dials
  static float height(int singers, float w, int size);
  float lay(const song::Song& s, int track, float x, float y, float w, int size);  // its bottom
  void clear() { *this = VocalQuick(); }
  bool shown() const { return !edit.isEmpty(); }
  At at(SkPoint p) const;
  SkRect rect(At a) const;
  std::string help(At a) const;
  bool idle(int k) const { return plain && k == kDials - 1; }  // S sounds, with a real singer: it does nothing
  // the chip's singer silent or heard again: one undo step. false = the last chip stands for the singers without one ("+3")
  bool toggle(song::Song& s, int track, int chip) const;
  // held: the dial in the hand, which stands at n
  void paint(SkCanvas* c, const Ctx& x, Lit& lit, const ArrangeScreen* A, const song::Song& s, int track, int held, double n, At hot) const;

  SkRect dials[kDials] = {};
  std::vector<SkRect> chips;
  std::vector<song::vocals::Singer> crew;
  std::vector<std::string> names;  // of the crew
  bool plain = false;              // a real singer, not song::vocals::robot
  SkRect edit = SkRect::MakeEmpty();
};

// two heads, for "these are the singers"
void singersIcon(SkCanvas* c, const SkRect& r, SkColor col);

}  // namespace fn::ui
