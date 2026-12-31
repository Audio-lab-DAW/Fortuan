// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task RST-B): the extra parts of the transport bar (the old app's "Edit transport bar" > Add): a flexible gap,
// a fixed space, a divider, time of day, song progress, tap tempo, loop length, work timer, section, previous / next section,
// MIDI light, clip counter, Night (a moon that opens its slider). Added on the Workshop's Controls page; kept in the setting ui.extras ("tod.1,gap.1").
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/ui/view.h"

namespace fn::ui {

class ArrangeScreen;

struct ExtraKind { const char* id; const char* name; const char* hint; float width; };
const std::vector<ExtraKind>& extraKinds();
const ExtraKind* extraKind(const std::string& id);

// what the parts show: read by them once a frame, from what the screen knows anyway (no timers of their own)
struct ExtraState {
  double worked = 0, open = 0;  // seconds this song was worked on, and open
  int midiNote = -1;            // the last note played in, and when
  double midiAt = -10;
  int clips = 0;                // how often the master went over
  bool over = false;
};

class BarExtra : public View {
 public:
  BarExtra(ArrangeScreen* s, const ExtraKind& k);
  void step(double now);  // looks at the values; draws again only when what it shows changed
  void paint(SkCanvas* c, const Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void wake(double) override;
  std::string describe() const override { return fKind.name; }
  const std::string& text() const { return fText; }
  const ExtraKind& kind() const { return fKind; }

 private:
  void slide(float x);  // Night: the slider goes to this place
  ArrangeScreen* fS;
  const ExtraKind& fKind;
  std::string fText, fSub;
  float fPart = 0;      // progress 0..1
  bool fHot = false, fBig = false, fHeld = false;
  int fOver = 0;        // the arrow under the pointer (-1, 1)
  SkColor fInk = 0;
};

}  // namespace fn::ui
