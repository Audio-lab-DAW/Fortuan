// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: desktops that slide with the fingers, as on a Mac (Ilja, 27 Dec 2026). docs/native-ui/desktops.md.
//   The desktops, left to right: the song, the Mixer as a full window, then every other program that fills the screen.
//   Song and Mixer are one view tree, so only one of them is alive; the other one is a still picture while both can be seen.
//   All of them at once, small, as Mission Control (fingers up, Ilja, 29 Dec 2026): the desktop that is seen draws back into its
//   place among the others, and a click on one goes there.
//   A slide puts two finished pictures side by side: nothing is painted again for it. Between slides nothing of this runs.
// This file knows no window system: DeskSystem does what only that can do (platform/linux/desk_x11.h; a pretended one in tests).
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace fn {
class AppCore;
struct PointerEvent;
struct KeyEvent;

struct DeskPanel { sk_sp<SkImage> pic; int x = 0, y = 0; };  // a plug-in's own window as it was seen, pixels of the app's window

class DeskSystem {
 public:
  virtual ~DeskSystem() = default;
  virtual std::vector<uint64_t> programs() = 0;  // the ones that fill the screen, beside Fortuan, always in the same order
  virtual uint64_t front() = 0;                  // the one that is seen now; 0 = Fortuan, ~0 = something that no slide may take away
  // a slide begins: Fortuan comes in front, windows of plug-ins leave the screen. Their pictures, if Fortuan was in front
  // `desk`: the song's or the Mixer's, the one of the two that is seen or was seen last
  virtual std::vector<DeskPanel> begin(uint64_t front, uint64_t desk) = 0;
  virtual void draw(SkCanvas* c, uint64_t program, float x) = 0;  // its picture of now, left edge at x
  virtual std::string name(uint64_t program) { return "Program"; }  // under its small picture
  virtual void windows(SkCanvas*, uint64_t desk, float x) {}  // smaller windows of other programs that stand on the song's or the Mixer's desktop
  virtual void end(uint64_t front, uint64_t desk) = 0;  // the slide is over: this program is seen, or with 0 this desktop
};

class Desktops {
 public:
  Desktops(AppCore& a, std::unique_ptr<DeskSystem> sys);
  ~Desktops();

  // the fingers, in millimetres on the trackpad and seconds (any clock). Up shows all desktops, down goes back
  void swipeBegin(double t);
  void swipeMove(float dxMm, float dyMm, double t);
  void swipeEnd(double t, bool cancelled);
  bool step(int by);                 // one desktop to the right (1) or left (-1), by a key; false = there is none
  bool all();                        // all desktops at once, or back (a key)
  bool pointer(const PointerEvent& e);  // while all are shown: true = it was for the small pictures
  bool key(const KeyEvent& e);
  bool showsAll() const { return fOn && fAll; }
  double back() const { return fO; }  // 0 = one desktop fills the screen, 1 = all are small
  SkRect card(int k) const;          // where a desktop's small picture stands, points of the app's window
  int picked() const { return fPick; }
  bool leaveMixer();                 // from the Mixer's desktop back to the song

  bool sliding() const { return fOn; }
  bool moving() const { return fOn && (fRest || fORest); }  // by itself, without fingers
  // another program's desktop is seen: the window app paints only now and then (main_linux.cpp)
  bool covered() const { return fCovered; }
  void seen() { fCovered = false; }  // Fortuan's window came to the front without a slide
  double place() const { return fX; }  // 0 = the song, 1 = the Mixer ...; between two while it slides
  int count() const { return (int)fDesks.size(); }
  void frame(double now);            // AppCore, before each frame: cheap while nothing slides

  static constexpr float kTravel = 70;   // millimetres for one desktop
  static constexpr float kUp = 45;       // and from one desktop to all of them
  static constexpr double kSpring = 14;  // how fast it comes to rest, 1/s: about 0.4 s

 private:
  enum : uint64_t { kSong = 0, kMixer = 1 };  // in fDesks; programs have their own number, never one of these
  bool open(bool fingers);                       // the slide begins (or goes on, when it was still coming to rest)
  void settle(int to, double v);
  void close();
  void look();                      // the pictures both sides need
  void turn(uint64_t desk);          // the view tree becomes this one, a still of the other is kept
  bool tree(uint64_t desk) const { return desk <= kMixer; }
  bool draw(SkCanvas* c, const std::function<void(float)>& live);
  // all desktops at once (desktops_all.cpp)
  void allMove(float dx, float dy, double t);
  void allEnd(double t, bool cancelled);
  void allSettle(double to, double v);
  void allFrame(double now);
  void allDraw(SkCanvas* c);
  void choose(int k);
  int cardAt(float x, float y) const;
  SkRect place(int k, float w, float h) const;  // for a window of this size
  double held(double raw) const;     // the place for where the fingers are: past the first and last one it gives way less and less

  AppCore& fA;
  std::unique_ptr<DeskSystem> fSys;
  std::vector<uint64_t> fDesks;
  std::map<uint64_t, sk_sp<SkImage>> fStill;
  std::map<uint64_t, std::vector<DeskPanel>> fPanels;
  uint64_t fTree = kSong;
  bool fOn = false, fFingers = false, fMine = false, fRest = false, fDrop = false, fCovered = false;
  int fStart = 0, fTo = 0;
  double fX = 0, fRaw = 0;           // the place, and where the fingers have it
  double fD = 0, fV = 0, fT0 = -1;   // coming to rest: how far off and how fast it began, and when
  double fNow = -1;
  float fSumX = 0, fSumY = 0;
  bool fAll = false, fORest = false;  // all are shown, or on the way there or back; by itself
  double fO = 0, fORaw = 0, fOTo = 0, fOD = 0, fOV = 0, fOT0 = -1;
  int fPick = 0, fHot = -1;          // the one that the way back leads to, and the one under the pointer
  float fAcross = 0, fW = 0, fH = 0;  // fingers sideways while all are shown; the window in points
  struct At { double t, x; };
  std::deque<At> fPath;              // the last tenth of a second, for the speed at the end
};

}  // namespace fn
