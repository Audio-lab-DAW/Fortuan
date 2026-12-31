// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the film over the tracks (docs/native-ui/video.md): its frames side by side, each shot from its first one on,
// and under them the film's own sound. On it the moments as flags and the mood line, under it the sounds the film asks for, a row for each kind. It lies in seconds: when the tempo changes the
// music moves under it. A drag on the frames winds the film; a double-click adds a moment.
#pragma once
#include <map>
#include <string>

#include "core/ui/widgets.h"
#include "video/scorer.h"

namespace fn::ui { class ArrangeScreen; }

namespace fn::video {

class FilmRow : public ui::View {
 public:
  static constexpr float kH = 56, kRow = 15, kFlag = 20, kWave = 20;
  explicit FilmRow(ui::ArrangeScreen* s) : fS(s) { height(kH); clips = true; outset = 0; scrolls = 1; }
  Scorer* scorer = nullptr;
  void sync();                              // its height: the sounds show in their step
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  bool key(const KeyEvent& e) override;
  bool canFocus() const override { return true; }
  std::string hintAt(SkPoint p) const override;
  void paintLines(SkCanvas* c, const ui::Ctx& x, const SkRect& area) const;  // the moments through the tracks (ArrTimeline)
  void otherFilm() { fMean.clear(); }
  float frameH() const;                     // of the frames: the film's own sound takes the rest
  bool rows() const { return fRows; }
  float xOf(double s) const;
  double secAt(float px) const;
  SkRect flagAt(int i) const;               // tests click there
  SkRect needAt(int i) const;

 private:
  int flagUnder(SkPoint p) const;
  int needUnder(SkPoint p, int* edge) const;
  int moodUnder(SkPoint p) const;
  SkPoint moodAt(int i) const;
  double snapped(double s, bool free) const;  // onto a frame, or a cut close by
  void paintStrip(SkCanvas* c, const ui::Ctx& x);
  void paintNeeds(SkCanvas* c, const ui::Ctx& x);
  SkColor meanOf(double s, const sk_sp<SkImage>& i);
  ui::ArrangeScreen* fS;
  enum class G { None, Wind, Flag, Tail, Need, NeedL, NeedR, NewNeed, Mood } fG = G::None;
  std::string fId;
  int fI = -1;
  double fS0 = 0, fA0 = 0, fB0 = 0;
  SkPoint fP0{0, 0};
  bool fMoved = false, fRows = false;
  std::map<double, SkColor> fMean;          // of a shot's first frame, by its time
};

class FilmHead : public ui::View {          // left of it: the film's name, its time, the eye
 public:
  explicit FilmHead(ui::ArrangeScreen* s) : fS(s) { height(FilmRow::kH); clips = true; outset = 0; }
  Scorer* scorer = nullptr;
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void clock();                             // the playhead moved

 private:
  ui::ArrangeScreen* fS;
  std::string fClock;
};

}  // namespace fn::video
