// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the film's picture in a window of its own (docs/native-ui/video.md). It shows the frame at the playhead, also
// while the film is wound or a moment is moved. Before every moment a ring with its picture fills at the top right (Ilja's pick
// CD3, in place of the bar that crosses the picture for conductors of film music) and a round flash marks a must; at its foot
// stands what comes next and in how many beats. A, B and C in its title are takes: other music for the same film.
#pragma once
#include <memory>
#include <string>

#include "core/ui/widgets.h"
#include "video/scorer.h"

namespace fn::video {

class Screen;

class Picture : public ui::Box {
 public:
  explicit Picture(Scorer& s);
  ~Picture() override;
  static Picture* open(Scorer& s);
  void playhead();                        // the film's second changed
  void frameCame();                       // a frame was decoded
  void refresh();
  void size(float w);                     // of the picture, points
  Screen* screen() const { return fScreen; }
  ui::Button* takeButton(int i) const { return fTakes[i]; }  // A, B, C in its title
  std::string describe() const override { return "Film picture"; }

 private:
  std::vector<ui::MenuItem> own();
  Scorer& fS;
  Screen* fScreen = nullptr;
  ui::Button* fTakes[3] = {};
};

class Screen : public ui::View {
 public:
  explicit Screen(Scorer& s) : fS(s) { grow(); clips = true; outset = 0; useful(); }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  void paintOverlay(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  Cursor cursorAt(SkPoint p, uint32_t mods) const override;
  std::string hintAt(SkPoint p) const override;
  void playhead();
  void themeChanged() override { invalidate(); }
  const Moment* coming(double* in = nullptr) const;  // the next moment, and in how many seconds
  float ring(const Moment** of = nullptr) const;  // how far the ring is filled, 0..1, -1 = none
  bool punch() const;
  bool rings = true, flash = true, words = true;

 private:
  void useful() { tip.clear(); }
  SkRect room() const;                    // the picture inside of the view
  Scorer& fS;
  std::string fWords;
  bool fSizing = false, fMoving = false;
  float fW0 = 0, fX0 = 0;
};

}  // namespace fn::video
