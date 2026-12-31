// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the start-up splash.
// - openSplash(): the start-up splash: a full-window layer with the splash card, which is Fortuan OS's start picture made
//   small (Ilja, 28 Dec 2026: "the one with the blue glow"): the wave draws itself inside the logo, two rows of real
//   hieroglyph sentences light up group by group as they are read, the gold line comes last; under it a band with
//   "Fortuan", the version and what is going on. `step` is the loading: it is called on every frame after the card is
//   first drawn, until it returns true (so it is the real loading screen, and the light moves while a step waits for
//   another thread). Then the card stays one second, in which the logo is complete at the latest after 0.75 s, and dives
//   out; `done` runs when it is gone. A click or a key skips the wait.
//   (24 to 29 Dec 2026 it was a torch-lit wall, frame/wall.h, in git before 1.871.)
// No loop or timer: it uses the window's frame clock (wakeAt while it waits, animate() only while the splash is up).
#pragma once
#include <functional>
#include <string>

#include "core/ui/view.h"

namespace fn::frame {

// the version line under the title: "v1.789 · Axolotl" (set once at start-up by the app frame)
void setArtVersion(const std::string& version, const std::string& release);
const std::string& artVersionLine();

ui::View* openSplash(ui::Window& w, std::function<bool()> step, std::function<void()> done);

}  // namespace fn::frame
