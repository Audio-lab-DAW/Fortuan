// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: what desktops need from X11 (core/desktops.h): the swipes of three or four fingers, the other
// programs that fill the screen, and their pictures. docs/native-ui/desktops.md.
//   No compositor runs. A program that is not in front keeps its picture through X's Composite extension; the graphics chip
//   takes that picture as it is (GLX_EXT_texture_from_pixmap), so it is alive while it slides and nothing is copied over.
// Xlib's header gives plain words a meaning of their own, so only desk_x11.cpp includes it.
#pragma once
#include <functional>
#include <memory>

#include "core/desktops.h"

namespace fn::platform::x11 {

struct Swipe {
  enum Kind { Begin, Move, End, Cancelled, Left, Right, Up } kind;  // Left, Right, Up: the keys (Command + arrow)
  float dx = 0, dy = 0;  // millimetres on the trackpad
  double t = 0;          // seconds of the X server's clock
};

// one thread that sleeps until fingers or a key wake it; `got` runs on it
class SwipeReader {
 public:
  explicit SwipeReader(std::function<void(const Swipe&)> got);
  ~SwipeReader();
 private:
  struct In;
  std::unique_ptr<In> f;
};
int swipeFingers();  // 3, or 4 while "three fingers grab" is on (TOUCH_GRAB=on in the system's settings.env)

// display, window: Fortuan's own, as SDL has them. later(f): f on the main thread a moment from now
std::unique_ptr<DeskSystem> makeDesks(void* display, unsigned long window, std::function<void(std::function<void()>)> later);

}  // namespace fn::platform::x11
