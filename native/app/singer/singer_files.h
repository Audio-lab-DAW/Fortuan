// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the singing networks the user may download, and the window that asks. Vocal needs one
// to sing with a real voice; without it only the robot effect sings. Nothing is fetched until the user presses Download.
// One download state for each network, kept while the app runs: closing the window does not stop it.
// All calls on the UI thread.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "ai/models.h"

namespace fn::ui { class View; }
namespace fn::ai { struct AiServices; }

namespace fn::singer {

struct NetFile {
  std::string id, name, by, licence, link;
  ai::ModelFile file;             // where it is kept and what it must be; its url is filled from `urls`
  std::vector<std::string> urls;  // tried in this order
  std::string what;               // one short line: what it does
};
const std::vector<NetFile>& netFiles();
const NetFile* netFile(const std::string& id);  // null = no such network
std::vector<NetFile>& netFilesForTests();       // the same list, to give a test its own small files

bool have(ai::ModelStore& s, const std::string& id);
std::string pathOf(ai::ModelStore& s, const std::string& id);  // "" = no such network

enum class Stage { Idle, Loading, Checking, Ready, Failed };
struct State {
  Stage phase = Stage::Idle;
  double fraction = 0, megabytes = 0;  // of the download
  std::string error;                   // Failed: why, in words for the screen
};

bool available(ai::AiServices& ai);  // false: this build cannot download (the browser)
State state(ai::AiServices& ai, const std::string& id);
void start(ai::AiServices& ai, const std::string& id);
void stop(const std::string& id);    // ends within about a second and leaves nothing
bool remove(ai::AiServices& ai, const std::string& id);
// Told when a network has arrived, or is about to be removed (let go of the file then). Kept while the app runs.
void onReady(ai::AiServices& ai, std::function<void(const std::string& id)> f);
void onRemove(ai::AiServices& ai, std::function<void(const std::string& id)> f);

// the window of one network (download_window.cpp); asked again it comes to the front
ui::View* openDownload(ai::AiServices& ai, const std::string& id);

}  // namespace fn::singer
