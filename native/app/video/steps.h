// Fortuan Native: the six steps from a film to its music (docs/native-ui/video.md): Film, Moments, Tempo, Sounds, Level, Export.
// One line joins them, so the way through is seen at a glance: what is done has a tick, what is open now is filled, what
// waits for something has a dot. A click opens a step's own tools under it; any step can be opened at any time.
#pragma once
#include <string>
#include <vector>

#include "core/ui/widgets.h"
#include "video/scorer.h"

namespace fn::video {

class StepLine;
class FitList;

class Steps : public ui::View {
 public:
  explicit Steps(Scorer& s);
  ~Steps() override;
  void refresh();                         // something it shows changed; what is in it is built again only when it has to be
  bool tick(double now) override;
  SkRect stepRect(int i) const;           // in window points (tests)
  FitList* list() const { return fList; }

 private:
  void build();
  std::string form() const;               // what decides which tools stand there
  Scorer& fS;
  StepLine* fLine = nullptr;
  ui::View* fTools = nullptr;
  FitList* fList = nullptr;
  std::string fForm;
  std::vector<std::function<void()>> fLive;  // brings a shown number or text up to date
};

class FitList : public ui::View {         // the tempos that fit, best first: what lands, and by how much the others miss
 public:
  static constexpr float kLine = 24;
  explicit FitList(Scorer& s) : fS(s) { grow(); height(kLine * 6); clips = true; }
  void paint(SkCanvas* c, const ui::Ctx& x) override;
  bool pointer(const PointerEvent& e, SkPoint p) override;
  std::string hintAt(SkPoint) const override { return "Click a tempo to take it"; }

 private:
  Scorer& fS;
};

}  // namespace fn::video
