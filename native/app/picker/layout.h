// Fortuan Native: the Tool Picker, where every slot stands and what a point of the window means. Sums only: no drawing, no app.
// The rules:
//   - the middle is where the button went down and never moves while it is held
//   - half circle and fan TURN at an edge of the window, by eighths; in a corner they get narrower and wider apart, too
//   - every other shape moves in from the edge; a flick counts from the press all the same
//   - in circles only the direction counts: the whole screen behind a slot is its target. In grids the nearest slot wins
#pragma once
#include <vector>

#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"
#include "picker/model.h"

namespace fn::picker {

struct Metrics {      // points, before the picker's own size
  float radius = 84;  // the smallest first ring
  float fan = 132;    // and of the fan
  float gap = 6;      // between two slots
  float margin = 8;   // to the edge of the window
  float dead = 14;    // around the press: no slot. A hand's measure, it does not grow with the picker
  float flick = 28;   // so far is a flick, before anything is drawn
  float reach = 48;   // so far beside a grid its nearest slot still counts
};

struct Spot {
  SkRect r = SkRect::MakeEmpty();  // window points
  float a = 0, a0 = 0, a1 = 0;     // rings: its direction and its two sides, degrees clockwise from up
  int ring = 0;
  SkPoint c() const { return {r.centerX(), r.centerY()}; }
};

struct Layout {
  Shape shape = Shape::Half;
  SkPoint at{0, 0};       // where the button went down
  SkPoint mid{0, 0};      // the middle of what is drawn
  float scale = 1;        // smaller than asked where the window has no room
  float turn = 0;         // half circle and fan: degrees
  float span = 360;       // from the first to the last slot of the first ring
  float radius[2] = {0, 0};
  float thick = 0;        // rings: how deep one is
  bool rings = false;     // directions count, not places
  bool open = false;      // rings: a part of a circle, so there are directions without a slot
  float dead = 14, reach = 48;
  std::vector<Spot> spots;

  // hold: the button is still down, so the place it went down at is no slot even where one is drawn over it. -1 = none
  int hit(SkPoint p, bool hold) const;
  int flick(SkPoint p) const;  // the same for a move from the press before anything is seen
  bool still(SkPoint p) const { return SkPoint::Distance(p, at) <= dead; }
  SkRect bounds() const;       // all slots
  bool inside(SkSize window, float margin = 0) const;

 private:
  int near_(SkPoint p) const;
};

// sizes: one for each slot, points (grids give all of them the biggest). k = the picker's own size
Layout layOut(Shape s, const std::vector<SkSize>& sizes, SkPoint at, SkSize window, float k = 1, const Metrics& m = {});

float bearing(SkPoint from, SkPoint to);  // degrees clockwise from up, -180 .. 180
float turned(float a);                    // the same angle within -180 .. 180
SkPoint along(SkPoint from, float a, float dist);

}  // namespace fn::picker
