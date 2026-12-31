// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Tool Picker, where every slot stands and what a point of the window means. Sums only: no drawing, no app.
// The rules:
//   - the middle is where the button went down and never moves while it is held; every shape leaves it free
//   - half circle and fan TURN at an edge of the window, 15 degrees at a time; in a corner they get narrower and wider apart, too
//   - every other shape moves in from the edge; a flick counts from the press all the same
//   - in circles only the direction counts: the whole screen behind a slot is its target. In grids the nearest slot wins
//   - a ring is as wide as its names need: no two slots over each other, and a wedge holds what stands on it
// The numbers are the designer's (28 Dec 2026).
#pragma once
#include <vector>

#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"
#include "picker/model.h"

namespace fn::picker {

struct Metrics {       // points, before the picker's own size
  float half = 70, circle = 70, fan = 86, rings = 52, compass = 54;  // the smallest first ring of each
  float halfSpan = 210, fanSpan = 120, fanSpan2 = 150;               // degrees
  float gap = 4;       // between two boxes
  float cut = 1;       // between two slots of one panel
  float rim = 4;       // a wedge around what stands on it
  float hole = 36;     // grid of four columns, column, row: the free place at the pointer
  float margin = 4;    // to the edge of the window
  float dead = 14;     // around the press: no slot. A hand's measure, it does not grow with the picker
  float flick = 28;    // so far is a flick, before anything is drawn
  float click = 24;    // so far beside the picker a click still means its nearest slot
  bool joined = true;  // one panel cut into slots: rings are wedges
};

struct Spot {
  SkRect r = SkRect::MakeEmpty();  // window points. A wedge: the box of what stands on it
  float a = 0, a0 = 0, a1 = 0;     // rings: its direction and its two sides, degrees clockwise from up
  float r0 = 0, r1 = 0;            // rings: from and to, from the middle
  int ring = 0;
  SkPoint c() const { return {r.centerX(), r.centerY()}; }
};

struct Layout {
  Shape shape = Shape::Half;
  SkPoint at{0, 0};       // where the button went down
  SkPoint mid{0, 0};      // the middle of what is drawn
  float scale = 1;        // smaller than asked where the window has no room
  float turn = 0;         // half circle and fan: degrees
  float split = 0;        // two rings: from here on it is the second
  float hex = 0;          // honeycomb: a cell's middle to its corner
  bool rings = false;     // directions count, not places
  bool open = false;      // rings: a part of a circle, so there are directions without a slot
  bool wedges = false;
  float dead = 14, click = 24;
  std::vector<Spot> spots;

  // hold: the button is still down, so the place it went down at is no slot even where one is drawn over it, and however far
  // away the nearest slot counts. -1 = none
  int hit(SkPoint p, bool hold) const;
  int flick(SkPoint p) const;  // the same for a move from the press before anything is seen
  bool still(SkPoint p) const { return SkPoint::Distance(p, at) <= dead; }
  bool past(int i, SkPoint p) const;  // the hand has gone out through this slot's outer edge
  SkRect area(int i) const;    // all that is drawn of a slot
  SkRect bounds() const;       // all slots
  bool inside(SkSize window, float margin = 0) const;

 private:
  int closest(SkPoint p) const;
};

// sizes: one for each slot, points (grids give all of them the biggest). k = the picker's own size
Layout layOut(Shape s, const std::vector<SkSize>& sizes, SkPoint at, SkSize window, float k = 1, const Metrics& m = {});

float bearing(SkPoint from, SkPoint to);  // degrees clockwise from up, -180 .. 180
float turned(float a);                    // the same angle within -180 .. 180
SkPoint along(SkPoint from, float a, float dist);

}  // namespace fn::picker
