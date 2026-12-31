// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Vocal's real voice in the app (singer/keeper.h does the work): what it asks the app, and when it goes on.
#include <algorithm>
#include <thread>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "files/files.h"
#include "singer/keeper.h"
#include "singer/singer_files.h"
#include "song/song.h"
#include "vocal/window.h"

namespace fn {

void AppCore::wireSinger() { wireSinger(nullptr); }
void AppCore::wireSinger(std::unique_ptr<singer::Network> net) {
  const std::string dir = fHost.settingsDir();
  singer::SoulxAt at;
  at.program = singer::singerProgram();
  at.logs = dir + "/logs";
  at.chip = fFrame->info.platform == "mac-arm64";
  at.threads = std::clamp((int)std::thread::hardware_concurrency() / 2, 1, 8);
  at.file = [this] { return singer::have(fAi->store, "soulx") ? singer::pathOf(fAi->store, "soulx") : std::string(); };
  singer::Keeper::Host h;
  h.beat = [this] { return fArr->playBeat(); };
  h.playing = [this] { return fArr->playing(); };
  h.waits = [this] { return fArr->recording() || fEnergy.jobsWait(); };
  h.why = [this] { return std::string(fEnergy.jobsWait() ? "power" : "the recording"); };
  h.changed = [this] { fArr->soundChanged(true); };
  h.shows = [this] { vocal::singerShows(*this); };
  if (!net) net = singer::makeSoulx(std::move(at));
  fSinger = fUi.root()->add<singer::Keeper>(std::move(net), dir + "/sung", std::move(h));
  song::setSungLines([this](const std::string& track, const fm::Value& inst, const song::TempoMap& tempo, bool live) { return fSinger->dress(track, inst, tempo, live); });
  fArr->onSceneMade = [this] { fSinger->liveDone(); };
  if (fFiles2) fFiles2->exportNote = [this] { return fSinger ? fSinger->exportNote() : std::string(); };
  // it has arrived: the lines of the open song are looked up again and sung
  singer::onReady(*fAi, [this](const std::string& id) { if (id == "soulx" && fSinger && fArr->song()) fArr->soundChanged(true); });
  singer::onRemove(*fAi, [this](const std::string& id) { if (id == "soulx" && fSinger) fSinger->letGo(); });
}

void AppCore::dropSinger() {
  song::setSungLines({});
  if (fArr) fArr->onSceneMade = nullptr;
  if (fSinger) fSinger->quit();
  fSinger = nullptr;
}

}  // namespace fn
