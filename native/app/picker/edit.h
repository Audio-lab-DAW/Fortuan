// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Tool Picker, changing it right where it stands. The picker stays at its place, the rest of the app gets a
// little darker, and beside it is a tray with what a slot can be:
//   drag a slot onto another one   they change places; dragged out it is gone
//   the tray                       drag it into a slot, or click it: into the chosen slot, or the first empty one
//   Map                            a cable from the slot to the pointer: any button, dial or fader of the app (control_at.h).
//                                  It can be pulled out of the button, too. A click takes it, Escape stops
//   the question                   where one thing can work in several ways, two or three small drawings at the slot. One tap;
//                                  a click anywhere else leaves the first one
// Every change is kept at once, with its own undo until it closes. Cable, outline and what is dragged are drawn over the
// finished picture (paintOverlay): following the pointer paints nothing again.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/ui/anim.h"
#include "picker/layer.h"

namespace fn::picker {

class System;

class Editor : public ui::View {
 public:
  Editor(System& sys, ui::Window& w, const std::string& picker, int slot, SkPoint at, std::shared_ptr<Editor*> cell);
  ~Editor() override;
  std::function<void()> onDone;  // after it has closed

  void renewed();                // the pickers in the settings are other ones
  void letGo();                  // no release comes any more: whatever is in the hand goes back
  void done();
  bool undo();
  bool redo();

  // ---- what stands where, window points
  const Board& board() const { return fB; }
  const Picker& picker() const { return fP; }
  int chosen() const { return fSel; }
  bool mapping() const { return fMap >= 0; }
  bool asking() const { return fAsk >= 0; }
  const Control& under() const { return fOn; }               // while mapping: what a click takes
  SkRect chipRect(const std::string& id) const;              // of the tray
  SkRect buttonRect(const std::string& id) const;            // "map" "mode" "clear" "undo" "redo" "page" "less" "more" "any" "done"
  SkRect askRect(int i) const { return i >= 0 && i < (int)fTiles.size() ? fTiles[(size_t)i].r : SkRect::MakeEmpty(); }
  const std::vector<How>& ways() const { return fWays; }
  SkRect tray() const { return fTray; }

  void put(int slot, const Slot& s);
  void count(int slots);

  void fitTo(SkSize s) override;
  std::string describe() const override { return "Edit Tool Picker"; }
  bool canFocus() const override { return true; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  void paintOverlay(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool scroll(const ScrollEvent& e, SkPoint p) override;
  bool pinches() const override { return true; }
  bool key(const KeyEvent& e) override;
  bool tick(double now) override;
  void themeChanged() override { lay(); }

 private:
  struct Chip { Slot s; Face face; Kind kind; SkRect r; };
  struct Head { std::string text; SkPoint at; };
  struct Btn { std::string id, text, glyph; SkRect r; bool on = true, strong = false; };
  struct Tile { std::string how, name; SkRect r; };
  enum class What : uint8_t { None, Slot, Chip, Btn, Tile };
  struct Hit { What what = What::None; int i = -1; bool operator==(const Hit&) const = default; };
  Hit at(SkPoint p) const;
  int slotAt(SkPoint p) const;
  SkRect rectOf(Hit h) const;
  void lay();                       // everything's place anew, and all of it drawn again
  void layTray(SkSize room, const SkRect& beside, int cols);
  SkRect shrunk(const SkRect& r) const;                // from the tray at its full size to the window
  void change(const std::function<void(Picker&)>& f);  // one step of undo
  void take(Picker p);              // into the settings
  void hot(Hit h);
  void press(Hit h, SkPoint p);
  void button(const std::string& id, SkPoint p);
  void drop(SkPoint p);
  bool outside(SkPoint p) const;    // far enough from the picker that a slot let go there is taken away
  void give(const Slot& s);         // into the chosen slot, else the first empty one
  void ask(int slot);
  void anyCommand();
  void map(int slot, SkPoint p);
  void aim(SkPoint p);
  void mapped();
  void stopMap();
  void say(const std::string& s);
  std::string wayName(int slot) const;

  System& P;
  Actions& A;
  std::shared_ptr<Editor*> fCell;
  Picker fP;
  std::vector<Picker> fWas, fNext;  // undo and redo
  std::vector<std::string> fTracks; // whose button a slot was mapped from, by slot ("" = nobody's)
  Board fB;
  SkPoint fAt;                      // where the picker stands
  SkSize fRoom, fFit{-1, -1};
  SkRect fTray = SkRect::MakeEmpty();
  float fZ = 1;                     // how big the tray is drawn
  std::vector<Chip> fChips;
  std::vector<Head> fHeads;
  std::vector<Btn> fBtns;
  std::vector<Tile> fTiles;
  std::vector<How> fWays;
  SkRect fCount = SkRect::MakeEmpty();
  std::string fSay;
  int fSel = -1, fAsk = -1, fMap = -1;
  Hit fHot, fDown;
  bool fMoved = false, fMine = false, fGone = false;
  bool fSpent = false;              // this press has done its work already: its release does nothing
  SkPoint fFrom{0, 0}, fHand{0, 0};
  int fOver = -1;                   // the slot under what is dragged
  bool fPull = false;               // the cable is pulled with the button down
  Control fOn;
  ui::Spring fEnd, fSag;            // the cable comes out of the slot, and hangs
};

}  // namespace fn::picker
