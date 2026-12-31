// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Double, the tab of the audio clip editor for vocals (Ilja's picks DV1 and PL1, 28 Dec 2026). The clip shows the lead
// on top and its doubles under it, one lane each. One click makes two doubles from the one take, or lines up the singer's own other
// takes; then Tight, Level, Width and Soften S. In a lane every line leads from the lead's place to the word's own place: upright =
// together, orange = worth a look. A line is dragged to move its word, a click says that it is right, a double-click puts it back.
// Sound: timing/double.h, timing/lineup.h. Song: song/voice_lineup.cpp. docs/native-ui/tempo-lineup.md.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "rest/clip_modes.h"
#include "song/song.h"
#include "timing/timing_util.h"

namespace fn::rest {

class DoubleBar : public InClipBar {
 public:
  enum Source { Worked, Takes };          // doubles worked out from this take; the singer's own other takes
  DoubleBar(AppCore& app, ui::ArrangeScreen* s);
  void paintClip(SkCanvas* c, const ui::Ctx& x) override;
  bool press(int phase, SkPoint p, uint32_t mods, int clicks) override;
  std::string hint(SkPoint p) const override;
  static std::string leadOf(const song::Song& S, const std::string& clipId);  // of a double or a lined-up take: its lead, else the clip itself

  struct Mark { double lead = 0, own = 0, off = 0; int kind = 0; bool unsure = false; };  // seconds of the song; off: what a hand moved
  struct Lane {
    std::string id, name;
    int track = -1;
    SkColor col = 0;
    bool made = false, lined = false, use = true, mute = false;  // use: a take that Line up moves
    std::vector<Mark> marks;
  };
  const std::vector<Lane>& lanes() const { return fLanes; }
  Source source() const { return fSrc; }
  void setSource(Source s);
  void go();                              // the one button
  bool busy() const { return fBusy; }
  int unsure() const;
  double tightest() const;                // of the lined-up takes, 0 to 1
  const std::string& state() const { return fSay; }
  SkRect laneRect(int i) const;           // -1 = the lead (points of the timeline)
  float markX(int lane, size_t mark) const;

 protected:
  bool opened() override;
  void changed() override;
  void closed() override;

 private:
  enum Knob { Tight, Level, Width, Soft, kKnobs };
  struct Heard { std::string id; fm::Value clip; std::vector<timing::Pull> pulls; double like = 0; bool use = false; };
  void read();                            // the lanes as the song has them
  void show();
  void listen();                          // which other clips are takes of this one, and where their words lie
  void waves();
  void make();
  void lineUp();
  void turn(Knob k, float v, bool last);
  void again();                           // the worked-out doubles with the settings as they stand now
  std::vector<ui::MenuItem> sources();
  std::string others(const song::Clip& lead) const;
  float xOf(double sec) const;
  double secPerPoint() const;
  Source fSrc = Worked;
  std::vector<Lane> fLanes;
  std::vector<Heard> fHeard;              // the takes that were found
  std::string fHeardOf;                   // what they were looked for with
  struct Shape { std::string id; fm::Value of; double at = 0; timing::Wave w; };
  std::vector<Shape> fShapes;             // the waves, by clip
  bool fBusy = false, fDrawing = false, fAgain = false;
  int fJob = 0;
  int fLane = -1, fMark = -1;             // held
  float fX0 = 0, fDx = 0;
  song::Song::DoubleSetting fSet;
  ui::PicPill *fBy, *fGo;
  std::string fSay;                       // what there is, beside the lead's name
  ui::Slider* fKnobs[kKnobs];
};

DoubleBar* doubleBar();                   // the installed one
DoubleBar* installDoubleBar(AppCore& app, ui::ArrangeScreen* s);

}  // namespace fn::rest
