// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the hand of a dial (Ilja, 30 Dec 2026: smooth while it turns, sharp when it stands still). While it moves it
// is a line at any angle. At rest it stands on the nearest of 60 unevenly spaced angles, drawn with the best pixels a search
// found for that place; the value of the dial stays exact. How it was measured: docs/design/sharp-dials.md.
#pragma once
#include "include/core/SkColor.h"
#include "include/core/SkPoint.h"

class SkCanvas;

namespace fn::ui {

float handPlace(float deg);  // the nearest place, degrees

// when a hand is free and when it rests; no timers: step() from the view's tick
struct HandRest {
  void put(float deg) { fAt = fHome = deg; fFree = false; fRest = 1; }  // set from outside: it stands there at once
  bool move(float deg, double now);                                    // turned: true = step() has to be called on the next frames
  bool step(double now, double wait);                                  // true = call it again; `changed` = paint
  float wants() const { return fAt; }
  bool changed = false;
  bool still() const { return fRest >= 1; }
  float at() const;                                                    // where it is drawn, degrees
 private:
  float fAt = 0, fHome = 0, fRest = 1;
  bool fFree = false;
  double fMoved = 0, fLast = 0;
};

// the width a hand of w points gets, whole device pixels, and its hub moved to where that width fits the pixels
float handPixels(const SkCanvas* c, float w);
SkPoint handHub(const SkCanvas* c, SkPoint hub, float w);
// round ends reach w / 2 past r0 and r1; `on` = the colour under it
void drawHand(SkCanvas* c, SkPoint hub, float deg, float r0, float r1, float w, SkColor ink, SkColor on, bool still);

struct HandLook { float soft = 0, uneven = 0, light = 0; };  // for the tests: soft pixels, edge off its line (px), light against its area
HandLook handLook(float deg, float r0, float r1, int w, float ink, float on);  // device pixels; ink and on = brightness 0..1
int handsMade();  // patterns searched since the start

}  // namespace fn::ui
