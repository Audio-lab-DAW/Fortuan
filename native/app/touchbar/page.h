// Fortuan Native: one page of the touch strip above the keyboard (touchbar/bar.h). A page draws into the room it is given, in
// points (the strip is 30 points high), and is told where a finger is. It has no timer: changed() is asked with the app's own
// frames.
#pragma once
#include <memory>
#include <string>

#include "core/ui/view.h"
#include "include/core/SkCanvas.h"

namespace fn::ui { class ArrangeScreen; }

namespace fn::tbar {

struct App {                              // what the pages reach of the app
  ui::ArrangeScreen* arr = nullptr;
  std::function<bool()> recording;
  std::function<double()> volume;         // 0..1
  std::function<void(double)> setVolume;
  std::function<void()> used;             // a finger on the strip counts as use of the computer
};

class Page {
 public:
  virtual ~Page() = default;
  // what has to be drawn again since paint() ran last, empty = nothing. fresh = everything (it shows for the first time, or its room changed)
  virtual SkRect changed(const SkRect& room, float scale, double now, bool fresh) = 0;
  virtual void paint(SkCanvas* c, const ui::Ctx& x, const SkRect& room, float scale) = 0;
  // one finger at a time, wherever it goes after it came down in the page's room
  virtual void down(float px) {}
  virtual void move(float px) {}
  virtual void up() {}
  virtual void lost() { up(); }           // the finger is gone without being lifted (Fn, the strip went away): nothing may happen
  virtual double due() const { return 0; }  // asks for changed() at this time although nothing else happens (0 = no)
};

std::unique_ptr<Page> songPage(const App& a);

// a flat button's ground, and a text with its middle at (px, the middle of the strip)
void face(SkCanvas* c, const SkRect& r, bool down);
void word(SkCanvas* c, const ui::Ctx& x, const std::string& s, float px, float height, float size, SkColor col);

}  // namespace fn::tbar
