// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Vocal window (28 Dec 2026, wave 2 of the vocals): four steps in one window. Who sings, what they sing,
// which tune, how it sounds. It works on a clip of a Vocal track (the picked one, else the track's first), and makes the track
// and the clip with the first words where there is none. docs/native-ui/vocals.md.
#pragma once
#include "core/ui/view.h"

namespace fn {
class AppCore;
}

namespace fn::vocal {

ui::View* open(AppCore& app, int track = -1);   // opens it, or brings it to the front; track: on this Vocal track
void install(AppCore& app);     // its command and the entry in a Vocal clip's menu
void singerShows(AppCore& app); // the real voice (singer/keeper.h) says something else

}  // namespace fn::vocal
