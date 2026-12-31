// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the six steps from a film to its music (docs/native-ui/video.md): Film, Moments, Tempo, Sounds, Level, Export.
// Six numbered tabs (Ilja's pick SS2), so the way through is seen at a glance: what is done is green, the open one is lit, what
// waits for something has a dot. A click opens a step's own tools under it; any step can be opened at any time.
#pragma once
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "video/scorer.h"

namespace fn::video {

class StepLine;
class FitList;
class EachList;

class Steps : public ui::View {
 public:
  explicit Steps(Scorer& s);
  ~Steps() override;
  void refresh();                         // something it shows changed; what is in it is built again only when it has to be
  bool tick(double now) override;
  SkRect stepRect(int i) const;           // in window points (tests)
  SkRect tabRect(int i) const;            // in window points (the tutorials)
  FitList* list() const { return fList; }
  EachList* each() const { return fEach; }

 private:
  void build();
  std::string form() const;               // what decides which tools stand there
  Scorer& fS;
  StepLine* fLine = nullptr;
  ui::View* fTools = nullptr;
  FitList* fList = nullptr;
  EachList* fEach = nullptr;
  std::string fForm;
  std::vector<std::function<void()>> fLive;  // brings a shown number or text up to date
};

class FitList : public ui::View {         // the tempos that fit as a row of choices, best first, and how many musts land on each
 public:
  static constexpr float kLine = 26;
  explicit FitList(Scorer& s) : fS(s) { height(kLine); clips = true; outset = 0; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override;
  std::string hintAt(SkPoint) const override;
  SkRect chip(int i) const;

 private:
  Scorer& fS;
  int fHot = -1;
};

class EachList : public ui::View {        // every moment with where it falls beside its beat (Ilja's pick TF3)
 public:
  static constexpr float kLine = 26;
  static constexpr int kRows = 4;
  explicit EachList(Scorer& s) : fS(s) { height(kLine * kRows); clips = true; outset = 0; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  void hoverChanged() override;
  std::string hintAt(SkPoint) const override { return fS.sc.moments.empty() ? "" : "Click to go to a moment · Its mark stands left of line when it comes before its beat"; }
  SkRect cellRect(int n) const;           // of the n-th that shows
  std::vector<int> shown() const;

 private:
  int cols() const;
  Scorer& fS;
  int fHot = -1;
};

}  // namespace fn::video
