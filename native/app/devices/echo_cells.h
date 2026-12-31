// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Echo's own controls beside its dials (Ilja's pick CH1 TH3 GR1 PU1 LA1, 28 Dec 2026). A design line places them
// like the picture's tools: "c:@use" where to start, "c:@pads" the six characters, "c:@groove" the time as a rhythm, "c:@throw"
// the button that is held, "c:@lamps" what goes wrong and a click that repairs it.
// Catch uses the same strips for its sounds and harmonies ("c:@snda", "c:@sndb", "c:@harm", catch_panel.cpp).
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/ui/view.h"
#include "include/core/SkColor.h"
#include "include/core/SkSize.h"

namespace fn::dev {

inline constexpr const char* kEchoCells[] = {"@use", "@pads", "@groove", "@throw", "@lamps", "@snda", "@sndb", "@harm"};  // the last three are Catch's (catch_panel.cpp)
bool echoCell(const std::string& k);
SkSize echoCellSize(const std::string& k);
inline bool catchCell(const std::string& k) { return k == "@snda" || k == "@sndb" || k == "@harm"; }  // its two sounds and its harmony, all in view
bool drawCatchSign(SkCanvas* c, const std::string& s, SkPoint m, SkColor col);  // "wave:strings", "harm:35"; false: not one of its signs

// words side by side in one black well, one of them chosen or none; with signs: a small drawing over each word
class EchoStrip : public ui::View {
 public:
  struct Cell { std::string sign, name, tip; int wide = 1; };
  EchoStrip(std::string what, std::vector<Cell> cells, int perRow, SkColor color);
  std::function<void(int i)> onPick;
  std::function<void(SkPoint at)> onMenu;  // a right-click
  void lead(const std::string& s);  // a letter before its cells: which of two alike strips this is
  void set(int on);                        // -1 = none
  void rename(int i, const std::string& name);
  int on() const { return fOn; }
  int count() const { return (int)fCells.size(); }
  SkRect cell(int i) const;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override { fHot = -1; invalidate(); }
  std::string hintAt(SkPoint p) const override;
  std::string describe() const override { return fWhat; }

 private:
  int at(SkPoint p) const;
  std::string fLead;
  float fIn = 0;  // the room of the letter
  std::string fWhat;
  std::vector<Cell> fCells;
  int fPer, fOn = -1, fHot = -1;
  bool fSigns;
  SkColor fColor;
};

// lit while it is held
class HoldButton : public ui::View {
 public:
  HoldButton(std::string name, SkColor color);
  std::function<void(bool down)> onHold;
  bool held() const { return fHeld; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override { invalidate(); }
  std::string describe() const override { return fName; }

 private:
  std::string fName;
  SkColor fColor;
  bool fHeld = false;
};

// Mud, Crowded, Mono: how near each is to being heard as a fault (1 = it is). A lit one can be clicked
class EchoLamps : public ui::View {
 public:
  EchoLamps();
  std::function<void(int i, float value)> onFix;
  void set(const float v[3]);  // an engine's report; drawn anew only where something changed that can be seen
  float value(int i) const { return fV[i]; }
  bool lit(int i) const { return fLit[i]; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override { fHot = -1; invalidate(); }
  std::string hintAt(SkPoint p) const override;
  std::string describe() const override { return "echo lamps"; }
  SkRect cell(int i) const;

 private:
  float fV[3] = {}, fShown[3] = {};
  bool fLit[3] = {};
  int fHot = -1;
};

}  // namespace fn::dev
