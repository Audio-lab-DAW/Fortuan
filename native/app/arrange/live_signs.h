// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the signs that Live is on (Ilja, 27 Dec 2026; docs/native-ui/live-signs.md), wherever you are in the app:
// - LivePlate: a lit red plate "Live" in the middle of the top row, in place of the hints
// - LiveSigns: a line along the window's edge (Settings > Arrange > Live: it runs with the part, or stands), and the big word
//   that shows for a second when Live is switched on
// - the titles of the Mixer and of the Notes window say "Live" and what plays (ArrangeScreen::liveSays, TabTool::dot)
// They come in together. The look around them (black, larger parts, building tools a step back) is ArrangeScreen::setLiveLook.
#pragma once
#include <string>
#include <vector>

#include "core/ui/anim.h"
#include "core/ui/view.h"

namespace fn::ui {
class ArrangeScreen;

// Settings > Arrange > Live
struct LiveLook {
  std::string edge = "bar";  // bar, low, runs, line, corners, top, none
  bool thick = false, big = true, back = false, beat = true;
  // Ilja's stage picks, 30 Dec 2026 (live-signs.md): the countdown, the part signs, the clips, the track headers, the automation
  // lines, the Stage window's dials, the large warning
  bool count = true, parts = true, clips = true, tracks = true, lines = true, dials = true, warn = true;
  std::string mode = "dark";  // dark, light, amber
  bool operator==(const LiveLook&) const = default;
};

// what of the stage look is on right now (all off while Live is off): read where clips, headers and lines are painted
struct StageLook { bool parts = false, clips = false, tracks = false, lines = false, dials = false; };
inline StageLook stageLook;

// RC1: the take being recorded on stage, a red striped clip over its track
void drawStageTake(SkCanvas* c, const SkRect& r);

class LivePlate : public View {
 public:
  explicit LivePlate(ArrangeScreen* s);
  void paint(SkCanvas* c, const Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool hitSelf(SkPoint p) const override { return plate().contains(p.x(), p.y()); }
  bool tick(double now) override;
  void stilled() override { fDrop.end(); }
  std::string describe() const override { return "Live sign"; }

  void show(bool on);
  void beatTo(double beat, bool playing);  // it blinks on the beat while a part waits
  SkRect plate() const;                    // where it stands, in this view
  float light() const { return fLight; }   // 1 = fully lit
  bool lit() const { return fPlays; }      // false = the song stands: only its outline
  // the beat lamps beside it, one a beat of the bar (Ilja's pick, 30 Dec 2026)
  SkRect lamp(int i) const;                // in this view
  int lamps() const;                       // how many show; 0 = switched off, or no room
  int beatLit() const { return fBeat; }    // the lit one, -1 = none

 private:
  ArrangeScreen* fS;
  Glide fDrop;
  float fLight = 1;
  bool fPlays = false;
  int fBeat = -1, fBeats = 4;
};

// Over the whole window, and it takes no press. Its line is four thin overlays, one a side: nothing under it is painted again.
// As standard (Ilja, 31 Dec 2026): one bar along the top (or the foot) that fills with the part, a mark at each bar line, and in a
// window a frame of even width that follows its round corners. Full screen has the bar alone
class LiveSigns : public View {
 public:
  explicit LiveSigns(ArrangeScreen* s);
  bool hitSelf(SkPoint) const override { return false; }
  void covers(std::vector<SkRRect>&) const override {}
  bool tick(double now) override;
  void stilled() override;
  void pointerAt(SkPoint win) override;    // the tools that stand back come forward under the pointer
  std::string describe() const override { return "Live edge"; }

  void show(bool on);
  void look();                             // another choice in Settings
  void beatTo(double beat, bool playing);
  // for the four sides and the word
  void drawEdge(SkCanvas* c, const Ctx& x) const;  // window points
  void drawWord(SkCanvas* c, const Ctx& x, const SkRect& b) const;
  float around() const { return fAt; }     // how far the line has run round the window, 0..1
  float drawn() const { return fIn; }      // how much of it is drawn in
  bool wordShows() const { return fWord > 0 && fWord < 1; }
  float corner = 0;                        // the window's own round corners (AppCore); 0 = full screen or maximized
  SkRect bar() const;                      // the bar that fills, window points; empty while the edge is another one
  int marks() const { return fBars; }      // how many bars of the part it is divided into
  std::vector<View*> back;                 // what stands back
  static constexpr float kBack = 0.55f;

 private:
  void moved();
  ArrangeScreen* fS;
  View* fSide[4];
  View* fBig;
  bool fOn = false, fPlays = false;
  int fBars = 0;
  float fAt = 0, fIn = 0, fWord = 1;
  double fT0 = -1;
};

}  // namespace fn::ui
