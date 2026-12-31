// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Artist Name Lab (View > Artist Name Lab). Funny and serious artist names in sections: like the good ones and
// it learns the taste, take one with a confirmation, and let the assistant's AI write more in that taste. Its other half has names for the open song.
#pragma once
#include <string>

namespace fn {
class AppCore;
}

namespace fn::rest {

struct Reg;
void installNames(AppCore& app, Reg& C);
void openNames(AppCore& app, bool songs = false);  // songs: names for the open song
std::string artistName(AppCore& app);  // the one the user took ("" = none)

// what the headless test reads
struct NamesState {
  bool open = false, asking = false, writing = false, songs = false;
  int section = -2, shown = 0, liked = 0, total = 0;  // section -2 = liked, -1 = all
  std::string at, taken, say;                         // the name that is up, the user's own, the line at the foot
};
NamesState namesState();
}  // namespace fn::rest
