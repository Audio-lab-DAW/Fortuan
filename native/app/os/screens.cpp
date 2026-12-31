// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan OS: a second screen (os/screens.h).
#include "os/screens.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/set_list.h"
#include "os/folder_watch.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"
#include "song/song.h"

namespace fn::os {
namespace fs = std::filesystem;
using frame::Json;

namespace {
std::string stageFile() { const char* d = std::getenv("XDG_RUNTIME_DIR"); return std::string(d && *d ? d : "/run/user/1000") + "/fortuan.stage"; }
std::string plain(std::string s) { for (char& c : s) if ((unsigned char)c < 32) c = ' '; return s; }
}  // namespace

Screens::Screens(System& s) : fSys(s) {
  fSys.app.frame().prefs.define("os.screen", Json(std::string()));  // what the last one was for
  frame::CommandDef c;
  c.id = "os.screen";
  c.title = "Second screen…";
  c.group = "View";
  c.keywords = "beamer projector monitor stage mirror hdmi display";
  c.run = [this] { ask(); };
  c.enabled = [this] { return !fThere.empty(); };
  fSys.app.frame().cmds.add(c);
  fSys.app.frame().cmds.install(fSys.app.ui());
  const std::string dir = stateDir() + "/screens";
  std::error_code ec;
  fs::create_directories(dir, ec);
  fWatch = std::make_unique<FolderWatch>(dir, 700, [this, alive = std::weak_ptr<int>(fHere)] {  // a plug that is still moving comes and goes
    platform::onMain([this, alive] { if (!alive.expired()) read(); });
  });
  read();
}
Screens::~Screens() = default;

void Screens::read() {
  std::ifstream f(stateDir() + "/screens/list");
  std::vector<std::string> now;
  for (std::string l; std::getline(f, l);) if (!l.empty()) now.push_back(l);
  if (now == fThere) return;
  const bool more = now.size() > fThere.size();
  fThere = std::move(now);
  if (fThere.empty()) { fAsk = false; fSys.app.ui().dropNote("screen"); use("off"); return; }
  if (!more) return;
  if (!fSys.onStage()) { ask(); return; }
  const std::string last = fSys.app.frame().prefs.text("os.screen");
  if (last.empty()) fAsk = true; else use(last);
}

void Screens::ask() {
  fAsk = false;
  if (fThere.empty()) return;
  auto pick = [this](const char* what) { return [this, what] { fSys.app.frame().prefs.set("os.screen", Json(what)); use(what); }; };
  fSys.app.ui().notify("screen", "Second screen: what is it for?", 0, {{"Same picture", pick("same")}, {"Stage page", pick("stage")}, {"Leave it dark", pick("off")}});
}

void Screens::use(const std::string& what) {
  runTool({systemTool("screens"), what}, false, [this, alive = std::weak_ptr<int>(fHere)](bool ok, std::string why) {
    if (!ok && !alive.expired() && !fThere.empty()) fSys.app.ui().notify("Second screen: " + (why.empty() ? "no answer" : why), 3);
  });
}

void Screens::look() {
  if (fAsk && !fSys.onStage()) ask();
  if (fThere.empty()) return;
  if (SetList* l = fSys.app.setListIf()) {
    const int n = l->now(), next = l->next();
    const auto& v = l->songs();
    const std::string s = "song " + plain(n >= 0 && n < (int)v.size() ? v[(size_t)n].name : fSys.app.arrangement() && fSys.app.arrangement()->song() ? fSys.app.arrangement()->song()->name : std::string()) + "\nnext " + (next >= 0 && next < (int)v.size() && n >= 0 ? plain(v[(size_t)next].name) : "") + "\n";
    if (s == fSong && !fTold.empty()) return;
    fSong = s;
    tell(fLive, fSet);
  }
}

void Screens::tell(std::time_t live, int minutes) {
  fLive = live;
  fSet = minutes;
  if (fThere.empty()) return;
  const std::string s = fSong + "live " + std::to_string((long)live) + "\nset " + std::to_string(minutes) + "\n";
  if (s == fTold) return;
  const std::string f = stageFile();
  { std::ofstream o(f + ".new", std::ios::binary); o << s; if (!o.good()) return; }
  if (!std::rename((f + ".new").c_str(), f.c_str())) fTold = s;
}

}  // namespace fn::os
