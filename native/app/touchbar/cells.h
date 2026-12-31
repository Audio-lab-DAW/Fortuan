// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a page of the touch strip that is a row of cells (touchbar/page.h). A page says what its cells hold now; only
// cells that hold something else than before are drawn again. Looks: a button, a fader under its name, or words.
#pragma once
#include <string>
#include <vector>

#include "touchbar/page.h"

namespace fn::tbar {

constexpr double kLook = 1 / 30.0;  // seconds between two looks at levels and knobs (docs/perf/cpu-rules.md)

struct Cell {
  enum Look : uint8_t { Button, Fader, Words } look = Button;
  int id = -1;
  SkRect r = SkRect::MakeEmpty();
  std::string name, value;
  SkColor col = 0;             // Button: its ground while lit, its line below else (0 = none); Fader: the bar
  float v = -1, level = -1;    // Fader: where it stands and what sounds; Button: how far a lit one is through. 0..1, whole pixels
  bool lit = false, down = false, dim = false;
  bool operator==(const Cell&) const = default;
};

class CellPage : public Page {
 public:
  explicit CellPage(const App& a) : A(a) {}
  SkRect changed(const SkRect& room, float scale, double now, bool fresh) override;
  void paint(SkCanvas* c, const ui::Ctx& x, const SkRect& room, float scale) override;
  double due() const override { return fDue; }

 protected:
  virtual void build(std::vector<Cell>& out, double now) = 0;
  virtual bool moving() const { return false; }   // it has to look again soon although nobody touches it
  const Cell* at(float px) const;                 // the cell there, not Words
  float whole(float v, float w) const { return std::round(std::clamp(v, 0.f, 1.f) * w * fScale) / (w * fScale); }  // a step a pixel can show
  const App A;
  std::vector<Cell> fCells;
  SkRect fRoom = SkRect::MakeEmpty();
  float fScale = 2;
  bool fTouched = false;      // a finger did something: look now

 private:
  double fSeen = -1, fDue = 0;
};

// cells side by side that a finger slides through when they don't all fit; a tap picks one
class SlidePage : public CellPage {
 public:
  using CellPage::CellPage;
  void down(float px) override;
  void move(float px) override;
  void up() override;
  void lost() override { fHeld = -1; fTouched = true; }

 protected:
  static constexpr float kGap = 5;
  virtual void picked(int id) = 0;
  float slide() const { return fSlide; }
  void toView(float x, float w);   // x: from the row's start
  float fWide = 0;                 // how wide the whole row is; build() sets it
  int fHeld = -1;                  // the cell under a finger that has not slid
 private:
  float fSlide = 0, fDown = 0, fWas = 0;
  bool fSlid = false, fOn = false;
};

}  // namespace fn::tbar
