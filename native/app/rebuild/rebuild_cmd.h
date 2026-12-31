// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the command "Rebuild Song from Audio…" (Settings > Developer), the app's side of rebuild.h.
#pragma once
#include <functional>
#include <string>

#include "rebuild/rebuild.h"

namespace fn {
class AppCore;
}

namespace fn::rebuild {
void install(AppCore& app);
// The plan as a new song in a tab of its own: audio tracks that add up to the file, the notes on muted instrument tracks,
// sections, tempo. "" = done; else why not.
// Puts the drum kit on: the kit is rendered by the engine, what it does not reproduce goes on a "Drum Leftover" track, and
// the drum audio is muted. Kit plus leftover is the drum part, so the song is still the file. done(ok, why) comes later.
void playDevices(AppCore&, const Plan&, double sr, std::function<void(bool, std::string)> done);
// The nearest preset for every note track but the drums: one long note is cut out of its part, the instrument's presets
// are played at that pitch and the one that sounds most like it (the sample library's ear) goes on the track. The track
// stays muted. done(how many tracks got one) comes later.
void matchPresets(AppCore&, const Plan&, double sr, std::function<void(int)> done);
bool swapDevices(AppCore&);  // drums: kit and leftover, or the drum audio; false when the song has no such pair
std::string build(AppCore& app, const Plan& P, double sr);
}  // namespace fn::rebuild
