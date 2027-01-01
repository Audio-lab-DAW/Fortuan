// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the setup of a new app (Ilja's picks FM1 PR4 CC2 WL2 LS2 AG2 LA2, 28 Dec 2026; docs/native-ui/setup.md): four
// short questions on a card beside the part of the app each one is about. On the first start the app is nearly empty and every
// question adds its part, over a small example song. "More" in a question opens the rest of its settings. The same card comes
// back with "Set up again", where each group is kept or goes back to its default first.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/ui/anim.h"
#include "core/ui/widgets.h"
#include "setup/items.h"

namespace fn::setup {

void install(AppCore& app);  // the commands and the first start

class Tiles;
class Setup;
Setup* openSetup(AppCore& app, bool first);  // first: with the example song and the covers; else "Set up again"
Setup* current();                            // the open one, or null

class Setup : public ui::View {
 public:
  Setup(AppCore& app, bool first);
  ~Setup() override;

  static constexpr int kAgain = -1, kLast = 4;
  int step() const { return fStep; }                 // kAgain, 0..3 the questions, kLast the last page
  bool first() const { return fFirst; }
  bool moreOpen() const { return fMore; }
  const Step& now() const { return steps()[(size_t)fStep]; }
  AppCore& app() const { return fApp; }

  enum Do { None, Next, Back, More, Close, Finish, Tour, Rebuild };
  void act(Do a) { fDo = a; wakeAt(window()->now()); }  // on the next frame, never inside a button's own click
  void go(int step) { fTo = step; act(Rebuild); }
  void wearLook(const std::string& program);
  bool lookToo() const;
  void chosen(const std::string& item, const std::string& value);  // an option was picked on the card
  void point(const std::string& item);                              // the question whose later place is shown
  void drop(const ui::View* in);                                    // rows of choices under it are about to go
  void grown();                                                     // the card's content changed its height
  const std::string& pointed() const { return fPointed; }
  void keep(const std::string& group, bool on) { fBackTo[group] = !on; }
  bool keeps(const std::string& group) const { auto it = fBackTo.find(group); return it == fBackTo.end() || !it->second; }

  SkRect cardRect() const { return fCard->winRect(); }
  SkRect part() const;                               // what the question is about, window points; empty = the whole app
  SkRect later() const;                              // the button of the pointed question; empty = it is not on the screen
  enum Cover { Middle, Heads, Top, Foot, kCovers };
  bool covered(Cover c) const { return fCover[c].to > 0; }
  SkRect coverRect(Cover c) const;

  void fitTo(SkSize s) override { if (s != fFit) { fFit = s; width(s.width()).height(s.height()); } }  // a size asks for a layout: said again in every layout, the window would draw for ever
  bool hitSelf(SkPoint p) const override;
  bool canFocus() const override { return true; }
  bool ownsSpace() const override { return true; }
  bool pointer(const PointerEvent& e, SkPoint) override { return e.kind == PointerEvent::Down; }
  bool scroll(const ScrollEvent&, SkPoint) override { return true; }
  bool key(const KeyEvent& e) override;
  bool text(const TextEvent&) override { return true; }
  void veils(std::vector<SkRRect>& out) const;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool tick(double now) override;
  void wake(double now) override;
  void cardLaid();  // after every layout of the card
  std::string describe() const override { return "Setup"; }

 private:
  SkSize fFit{0, 0};
  void build();
  void buildAgain();
  void buildStep();
  void buildLast();
  void addItem(ui::View* to, const std::string& id);
  void addTest(ui::View* to, std::function<void()> after = {});
  void stand();
  void uncover(bool atOnce);
  void showNotes(bool on);
  void end(bool tour);
  void toneOff();
  AppCore& fApp;
  bool fFirst, fMore = false;
  bool shareTicked() const;
  void shareChosen();
  int fShare = -1;  // the share tick: -1 = not switched yet, else 0 / 1
  int fLookAsked = -1;  // "Its look and mixer too": -1 = not switched yet, else 0 / 1
  int fStep = 0, fTo = -2, fObs = 0;
  Do fDo = None;
  std::string fPointed;
  std::map<std::string, bool> fBackTo;
  std::vector<Tiles*> fTiles;
  ui::Box* fCard;
  ui::ScrollView* fScroll = nullptr;
  SkRect fStands = SkRect::MakeEmpty(), fSeen = SkRect::MakeEmpty(), fPart = SkRect::MakeEmpty(), fLater = SkRect::MakeEmpty();
  ui::Glide fCover[kCovers];
  double fFresh = 0;
  float fMost = -1;  // the tallest the card may be: the window less its margins
  int fReached = 0;
};

}  // namespace fn::setup
