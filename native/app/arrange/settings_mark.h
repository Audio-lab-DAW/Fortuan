// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Settings button at the right end of the top bar (Ilja, 30 Dec 2026; before that at its left end) is the
// logo's pill: the solid
// pill with the wave cut out of it is the whole button, with no button face around it. arrange/fortuan_logo.h draws it;
// docs/brand/README.md has the logo's other versions.
// The logo's end line stands beside it in gold, always. Under the pointer the line bends to the pill's round end and the wave
// becomes the kept version, every part as tall as the others, and runs. While Settings is open the line goes on round the pill
// and closes as a gold rim ("the line goes into the pill, not a glow"); it goes back when Settings closes, however it was closed.
// A press makes it a little smaller. Under the pointer a small arrow comes beside it: a right-click has more.
// Cost: nothing while it stands still (no frame; ArrangeScreen::nowAndThen waits on the platform for the soft wave). It is an overlay (View::paintOverlay), so the short moves paint
// nothing under it, and it moves inside its own fixed room: its neighbours never move. With Fewer animations, the
// lightest look or the computer's Reduce motion the states change at once; behind another app it does not move either.
#pragma once
#include <functional>

#include "arrange/frame_bars.h"
#include "core/ui/anim.h"
#include "core/ui/live_sign.h"

namespace fn::ui {

class SettingsMark : public WebButton {
 public:
  explicit SettingsMark(std::function<void()> onClick);
  void turn();                           // something that decides whether it may move changed
  bool moves() const;                    // it may move now
  float lift() const { return fHover.to; }   // 1 under the pointer and while Settings is open
  float rim() const { return fRim.to; }      // how far the line goes round the pill: 0 beside it, 1 all the way
  float squeeze() const { return fPress.to; }  // 1 while pressed
  // The wave runs through the pill like sound while the pointer is on it, and softly for a moment now and then (Ilja, 25 Dec 2026)
  void stir();
  bool waves() const { return fWaves; }
  static constexpr double kStir = 2.4;   // seconds of the soft one
  bool moving() const { return fPend || fHover.running(fNow) || fRim.running(fNow) || fPress.running(fNow); }

  std::function<bool()> front;           // the app is in front and nobody has left it alone for long
  std::function<bool()> settingsOpen;    // the Settings window is open
  // Low latency mode (Ilja, 23 Dec 2026): a blue dot at the pill's corner. 0 = off, 1 = on Auto and waiting, 2 = it acts now
  std::function<int()> lowLatency;

  void paint(SkCanvas* c, const Ctx& x) override;
  void paintOverlay(SkCanvas* c, const Ctx& x) override;
  void hoverChanged() override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool tick(double now) override;
  void stilled() override;
  void laidOut() override;               // a window opened or closed: Settings may be one of them

  static constexpr float kWidth = 43, kTall = 24;  // its room in the bar: the pill, the line round it and the arrow
  static constexpr float kBend = 0.3f;             // the line's way under the pointer: bent, not yet going round

 private:
  void go(Tween& w, float to, double d);
  void aim();        // out under the pointer or while Settings is open, else back
  bool fOpen = false;
  double fStamp = 0; // the window's clock when something started before a frame came
  bool fPend = false;
  double fNow = 0;   // frame clock of the picture shown
  Tween fHover, fRim, fPress;
  float running() const;                 // how much the wave runs at fNow
  bool fWaves = false, fSoft = false;
  double fSoftAt = -1;
  Tween fRun;                            // 1 under the pointer
  SignRun fPhase;
  double fBase = 0;                      // whole turns of the wave that are taken off, so that it goes back the short way
};

}  // namespace fn::ui
