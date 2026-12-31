// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Visuals, what a second screen (HDMI) shows while somebody plays (docs/native-ui/visuals.md). This part
// only knows notes, the beat, the song's part and pictures, and draws them into any canvas: no window, no song, no clock of
// its own, so the tests run it headless. The same input gives the same picture.
#pragma once
#include <vector>

#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace fn::visuals {

enum class Sound { Kick, Snare, Hat, Note };
Sound soundOf(int pitch, bool drum);  // drum: the note came from a kit

struct Moment {
  double now = 0;    // seconds, the frame clock
  double beat = 0;   // beats from the start of the song
  bool playing = false;
  int part = -1;     // the song's part under the playhead, -1 = the song has none
};

class Show {
 public:
  static constexpr double kRest = 8;       // seconds after the last note: then the picture stands and nothing draws
  static constexpr double kFlashGap = .34;  // two full-screen flashes are never closer (under 3 a second)

  std::vector<sk_sp<SkImage>> pictures;  // none: light on black
  bool calm = false;                     // the computer asks for dimmed flashing lights

  void hit(int pitch, float vel, bool drum, double at);
  void draw(SkCanvas* c, float w, float h, const Moment& m);
  bool moving(double now, bool playing) const { return playing || now - fLast < kRest; }
  // which picture: the song's part, without parts a new one every 8 bars
  int scene(const Moment& m) const;
  double flashedAt() const { return fFlash; }

 private:
  struct Note { double at; int pitch; float vel; Sound kind; };
  std::vector<Note> fNotes;  // the newest last, at most 32
  double fLast = -1e9, fFlash = -1e9, fChanged = -1e9;
  float fFlashVel = 0;
  int fScene = -1, fBefore = -1;
  unsigned fSparks = 0;
};

}  // namespace fn::visuals
