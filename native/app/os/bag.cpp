// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: what the user took along from another computer (Take to Fortuan OS there; plugins/os_bag.h). A card
// says what is there and asks. Free plug-ins on the list are only offered once that is switched on in the Free plug-ins window
// (Ilja, 27 Dec 2026: off, and it asks, it never fetches by itself).
#include <algorithm>
#include <filesystem>
#include <thread>

#include "core/app_core.h"
#include "os/files_window.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"
#include "rest/rest_util.h"
#include "sha256.h"

namespace fn::os {
namespace fs = std::filesystem;
using frame::Json;

namespace {
std::string count(size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }
// the same files again are not asked about twice: their names, sizes and when they last changed
std::string markOf(const plug::Bag& b) {
  std::string s;
  for (const auto* v : {&b.plugins, &b.songs})
    for (const std::string& p : *v) {
      std::error_code ec;
      const auto t = fs::last_write_time(p, ec);
      s += p.substr(p.rfind('/') + 1) + "|" + std::to_string(ec ? 0 : (long long)t.time_since_epoch().count()) + "|";
      const auto n = fs::is_regular_file(p, ec) ? fs::file_size(p, ec) : 0;
      s += std::to_string(ec ? 0 : n) + "\n";
    }
  return s.empty() ? s : fm::Sha256::hex(s).substr(0, 24);
}
constexpr size_t kKept = 40;  // answers that are remembered
bool seen(const frame::Prefs& P, const std::string& m) { return (" " + P.text("os.bagSeen") + " ").find(" " + m + " ") != std::string::npos; }
void keep(frame::Prefs& P, const std::string& m) {
  if (seen(P, m)) return;
  std::string s = P.text("os.bagSeen");
  while ((size_t)std::count(s.begin(), s.end(), ' ') + 1 >= kKept) s.erase(0, s.find(' ') + 1);
  P.set("os.bagSeen", Json(s.empty() ? m : s + " " + m));
}
}  // namespace

void System::bags() {
  if (onStage()) { fBags = true; return; }
  const std::vector<Drive> v = drives.list();
  for (const Drive& d : v) if (d.open()) bag(d);
}

void System::bag(const Drive& d) {
  std::thread([this, path = d.path, part = d.part] {
    auto b = std::make_shared<plug::Bag>(plug::readBag(path));
    if (b->empty()) return;
    const std::string mark = markOf(*b);
    platform::onMain([this, b, mark, path, part] {
      if (!drives.of(path)) return;  // it is gone already
      if (onStage()) { fBags = true; return; }
      const frame::Prefs& P = app.frame().prefs;
      if (!mark.empty() && !seen(P, mark)) bagCard(part, *b, mark);
      if (!P.flag(kFreeAsk)) return;
      std::vector<plug::BagFree> f;
      const auto& have = app.plugins().list().plugins;
      for (const plug::BagFree& x : b->free)
        if (!seen(P, "free:" + x.id) && std::none_of(have.begin(), have.end(), [&](const plug::Found& p) { return p.name == x.name; })) f.push_back(x);
      if (!f.empty()) freeCard(part, std::move(f));
    });
  }).detach();
}

void System::bagCard(const std::string& part, const plug::Bag& b, const std::string& mark) {
  std::string t;
  if (!b.plugins.empty()) t = count(b.plugins.size(), "plug-in", "plug-ins");
  if (!b.songs.empty()) t += (t.empty() ? "" : ", ") + count(b.songs.size(), "song", "songs");
  std::vector<ui::Window::NoteButton> n;
  n.push_back({"Bring in", [this, b, mark] {
    if (onStage()) { app.ui().notify("Not while Live is on", 0); return; }
    keep(app.frame().prefs, mark);
    if (!b.plugins.empty()) addPlugins(b.plugins);
    if (b.songs.empty()) return;
    copier.copy(b.songs, folder("songs"), Copier::Taken::Beside, [this](Copier::Result r) {
      if (!r.err.empty()) app.ui().notify("Songs could not be copied: " + r.err, 3);
      else app.ui().notify(r.copied ? count((size_t)r.copied, "song", "songs") + " copied to Songs" : "Already in Songs", r.copied ? 1 : 0);
      filesChanged(*this, true);
    });
  }});
  n.push_back({"Not now", [] {}});
  n.push_back({"Don't ask again", [this, mark] { keep(app.frame().prefs, mark); }});
  app.ui().notify("bag " + part, "From your other computer: " + t, 0, std::move(n), 40);
}

void System::freeCard(const std::string& part, std::vector<plug::BagFree> v) {
  const std::string t = v.size() == 1 ? v[0].name + " has a free Linux version. Get it?"
                                      : v[0].name + (v.size() == 2 ? " and " + v[1].name : " and " + std::to_string(v.size() - 1) + " more") + " have free Linux versions. Get them?";
  std::vector<ui::Window::NoteButton> n;
  n.push_back({v.size() == 1 ? "Get" : "Get all", [this, v] {
    if (onStage()) { app.ui().notify("Not while Live is on", 0); return; }
    app.ui().notify("Getting " + v[0].name + "…", 0);
    getFree(v, {});
  }});
  n.push_back({"Not now", [] {}});
  n.push_back({"Don't ask again", [this, v] { for (const auto& f : v) keep(app.frame().prefs, "free:" + f.id); }});
  app.ui().notify("bag free " + part, t, 0, std::move(n), 40);
}

// one after the other; the first that fails ends it, and says why
void System::getFree(std::vector<plug::BagFree> v, std::vector<std::string> got) {
  auto end = [this](const std::vector<std::string>& g) {
    if (g.empty()) return;
    app.ui().notify(g.size() == 1 ? g[0] + " is here now" : count(g.size(), "plug-in", "plug-ins") + " are here now", 1);
    plugsChanged();
    filesChanged(*this, true);
  };
  if (v.empty() || onStage()) { end(got); return; }
  const plug::BagFree f = v.front();
  v.erase(v.begin());
  runTool({systemTool("plugins"), "get", f.id}, false, [this, f, v = std::move(v), got = std::move(got), end](bool, std::string out) mutable {
    const Added r = readAdded(out);
    if (!r.why.empty()) { app.ui().notify(f.name + ": " + r.why, 2); end(got); return; }
    keep(app.frame().prefs, "free:" + f.id);
    got.push_back(f.name);
    getFree(std::move(v), std::move(got));
  });
}

}  // namespace fn::os
