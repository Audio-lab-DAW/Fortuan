// Fortuan Native: the Visuals in the app. The command "Visuals on Second Screen" asks the platform for a window on the other
// screen; the notes played on the Push, a keyboard or the computer's keys go to the Show, and the window asks for a picture
// only while something moves.
#pragma once
#include <string>

#include "visuals/show.h"

namespace fn {
class AppCore;
namespace ui { class View; }
namespace visuals {

class Wall {
 public:
  explicit Wall(AppCore& app) : fApp(app) {}
  void install();           // the command and the ear on the played notes
  bool on() const { return fOn; }
  void set(bool on);        // says so when there is no second screen
  void closed() { fOn = false; showPreview(); }  // the platform: its screen was unplugged
  void screensChanged();    // a screen came or went: asks once whether to start them on it
  void poke();              // the song started: the preview moves too
  ui::View* preview() const { return fPreview; }  // the small picture on the own screen, while they run
  bool needsFrame(double now) const;
  bool moving(double now) const;
  void draw(SkCanvas* c, float w, float h, double now);
  Show show;

 private:
  AppCore& fApp;
  bool fOn = false;
  std::string fScreen;  // the second screen that is there now ("" = none)
  ui::View* fPreview = nullptr;
  void showPreview();
  struct Heard { int pitch; float vel; bool drum; double age; };
  std::vector<Heard> fHeard;  // since the last picture
};

}  // namespace visuals
}  // namespace fn
