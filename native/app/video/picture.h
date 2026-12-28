// Fortuan Native: the film's picture in a window of its own (docs/native-ui/video.md). It shows the frame at the playhead, also
// while the film is wound or a moment is moved. A bar crosses it from the left before every moment (a streamer, as conductors
// of film music have it) and a round flash marks a must; at its foot stands what comes next and in how many beats.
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
  std::string describe() const override { return "Film picture"; }

 private:
  std::vector<ui::MenuItem> own();
  Scorer& fS;
  Screen* fScreen = nullptr;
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
  float streamer() const;                 // where the bar stands, 0..1, -1 = none
  bool punch() const;
  bool bars = true, flash = true, words = true;

 private:
  void useful() { tip.clear(); }
  SkRect room() const;                    // the picture inside of the view
  Scorer& fS;
  std::string fWords;
  bool fSizing = false, fMoving = false;
  float fW0 = 0, fX0 = 0;
};

}  // namespace fn::video
