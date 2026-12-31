// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: one page of the touch strip above the keyboard (touchbar/bar.h). A page draws into the room it is given, in
// points (the strip is 30 points high), and is told where a finger is. It has no timer: changed() is asked with the app's own
// frames.
#pragma once
#include <memory>
#include <string>

#include "core/ui/view.h"
#include "include/core/SkCanvas.h"

namespace fn::ui { class ArrangeScreen; }
namespace fn::ctl { class Model; }

namespace fn::tbar {

enum class Kind : uint8_t { Song, Volumes, Launch, Device, Presets, Stage, Notes };
constexpr int kKinds = 7;

struct Cue {                              // a jump that waits for the next bar of a song that plays
  double to = -1, at = 0, from = 0;       // beats; to -1 = none waits
  bool on() const { return to >= 0; }
};

struct App {                              // what the pages reach of the app
  ui::ArrangeScreen* arr = nullptr;
  ctl::Model* m = nullptr;                // what controllers see of the song: knobs, presets, parts, notes, commands
  std::function<Kind()> place;            // what the person works at now; the bar goes there when it changes
  std::shared_ptr<Cue> cue;               // Bar makes it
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
  // Fingers, wherever they go after they came down in the page's room. y: 0 = the strip's upper edge, 1 = its lower one
  enum Phase { Down, Move, Up, Lost };
  virtual bool many() const { return false; }  // true: touch() gets every finger, else one at a time
  virtual void touch(int /*id*/, float px, float /*y*/, Phase p) { p == Down ? down(px) : p == Move ? move(px) : p == Up ? up() : lost(); }
  virtual void down(float px) {}
  virtual void move(float px) {}
  virtual void up() {}
  virtual void lost() { up(); }           // the finger is gone without being lifted (Fn, the strip went away): nothing may happen
  virtual double due() const { return 0; }  // asks for changed() at this time although nothing else happens (0 = no)
};

const char* pageName(Kind k);
std::unique_ptr<Page> makePage(Kind k, const App& a);
std::unique_ptr<Page> songPage(const App& a);
std::unique_ptr<Page> volumesPage(const App& a);
std::unique_ptr<Page> devicePage(const App& a);
std::unique_ptr<Page> launchPage(const App& a);
std::unique_ptr<Page> presetsPage(const App& a);
std::unique_ptr<Page> stagePage(const App& a);
std::unique_ptr<Page> notesPage(const App& a);

bool isLive(const App& a);                 // Live is on: the parts go round
bool onlyShows(const App& a);              // Live or a recording: a finger may not move the song
void jump(const App& a, double beat);      // there: at once while the song stands, at the next bar while it plays
int barsLeft(const App& a, double end);    // from the playhead to there, the bar that plays counts
std::string leftWords(const App& a, bool& waits);  // Live's countdown: "4 bars left", or "Drop in 2" while a part waits (counts, bars when it is more than one)
void stepCue(const App& a);                // with every frame: the bar that a jump waits for is here

// a flat button's ground, and a text with its middle at (px, the middle of the strip)
void face(SkCanvas* c, const SkRect& r, bool down);
void word(SkCanvas* c, const ui::Ctx& x, const std::string& s, float px, float height, float size, SkColor col);

}  // namespace fn::tbar
