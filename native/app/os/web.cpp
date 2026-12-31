// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the web, see web.h.
#include "os/web.h"

#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

#include "../common/web_in.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "files/files.h"
#include "os/files_window.h"
#include "os/system.h"
#include "platform/linux/main_thread.h"

namespace fn::os {
namespace fs = std::filesystem;
using frame::Json;

// sleeps until something in the folder changed, and says so on the UI thread
class WebWatch {
 public:
  WebWatch(const std::string& dir, std::function<void()> f) : fF(std::make_shared<std::function<void()>>(std::move(f))) {
    if (pipe2(fStop, O_CLOEXEC)) return;
    fT = std::thread([this, dir] {
      const int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
      if (fd < 0) return;
      inotify_add_watch(fd, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_ONLYDIR);
      for (;;) {
        pollfd p[2] = {{fd, POLLIN, 0}, {fStop[0], POLLIN, 0}};
        const int n = poll(p, 2, -1);
        if (p[1].revents || (n < 0 && errno != EINTR)) break;
        char b[4096];
        bool hit = false;
        while (::read(fd, b, sizeof b) > 0) hit = true;
        if (hit) platform::onMain([f = std::weak_ptr(fF)] { if (auto g = f.lock()) (*g)(); });
      }
      close(fd);
    });
  }
  ~WebWatch() {
    if (fT.joinable()) { [[maybe_unused]] auto n = write(fStop[1], "x", 1); fT.join(); }
    for (int f : fStop) if (f >= 0) close(f);
  }

 private:
  std::shared_ptr<std::function<void()>> fF;  // gone with the watch: a call on its way finds nobody
  int fStop[2] = {-1, -1};
  std::thread fT;
};

namespace {
std::string nameOf(const std::string& p) { return fs::path(p).filename().string(); }
bool archive(const std::string& n) {
  std::string l = n;
  for (char& c : l) if (c >= 'A' && c <= 'Z') c += 32;
  for (const char* e : {".zip", ".tar", ".tar.gz", ".tgz", ".tar.xz", ".tar.zst", ".deb"}) if (const std::string x = e; l.size() > x.size() && l.compare(l.size() - x.size(), x.size(), x) == 0) return true;
  return false;
}
std::string many(int n, const char* one, const char* more) { return std::to_string(n) + " " + (n == 1 ? one : more); }
}  // namespace

Web::Web(System& sys) : s(sys) {
  std::error_code ec;
  fThere = access(systemTool("web").c_str(), X_OK) == 0;
  frame::Prefs& P = s.app.frame().prefs;
  P.define("web.volume", Json(0.7));
  P.define("web.pause", Json(true));
  if (!fThere) return;
  const char* run = std::getenv("XDG_RUNTIME_DIR");
  fDir = std::string(run && *run ? run : "/tmp") + "/fortuan-web";
  fDown = folder("downloads");
  fs::create_directories(fDir, ec);
  al::WebIn::get().open(fDir + "/sound");
  setVolume((float)P.number("web.volume"));
  fState = std::make_unique<WebWatch>(fDir, [this] { readState(); });
  fFiles = std::make_unique<WebWatch>(fDown, [this] { lookDownloads(); });
  for (const auto& e : fs::directory_iterator(fDown, ec)) fSeen.push_back(e.path().string());
  ui::ArrangeScreen* A = s.app.arrangement();
  if (A) {
    A->onWeb = [this] { press(); };
    A->onWebVolume = [this](float v) { setVolume(v); };
  }
  frame::CommandDef c;
  c.id = "os.web";
  c.title = "Web";
  c.group = "View";
  c.keywords = "browser internet firefox youtube video tutorial download picture in picture";
  c.run = [this] { press(); };
  s.app.frame().cmds.add(c);
  c.id = "os.webPause";
  c.title = "Pause web video while song plays";
  c.keywords = "youtube tutorial play stop";
  c.checked = [this] { return s.app.frame().prefs.flag("web.pause"); };
  c.run = [this] { frame::Prefs& Q = s.app.frame().prefs; Q.set("web.pause", Json(!Q.flag("web.pause"))); };
  s.app.frame().cmds.add(c);
  s.app.frame().cmds.install(s.app.ui());
  readState();
}
Web::~Web() {
  if (ui::ArrangeScreen* A = s.app.arrangement(); A && fThere) A->onWeb = nullptr, A->onWebVolume = nullptr;
  al::WebIn::get().on(false);
}

void Web::tool(const std::string& what) { runTool({systemTool("web"), what}, false, {}); }

void Web::press() {
  if (!fThere) return;
  if (fLive) { s.app.ui().notify("Web is off while Live is on", 0); return; }
  if (fGets >= 0) return;  // it is on its way
  if (!fRuns) {
    // the web's sound is made at the card's own rate, so nothing has to be converted
    const int rate = al::WebIn::get().cardRate.load();
    al::WebIn::get().pipeRate = rate > 0 ? rate : 48000;
    std::ofstream(fDir + "/buttons") << s.app.frame().prefs.text("sys.windowButtons") << "\n";  // which side its window has them
    std::ofstream(fDir + "/rate") << (rate > 0 ? rate : 48000) << "\n";
  }
  tool("open");
}

void Web::setVolume(float v) {
  v = std::clamp(v, 0.f, 1.f);
  al::WebIn::get().gain = v * v;
  if (std::abs(volume() - v) > .001f) { s.app.frame().prefs.set("web.volume", Json((double)v)); show(); }
}
float Web::volume() const { return (float)s.app.frame().prefs.number("web.volume"); }

void Web::show() {
  if (ui::ArrangeScreen* A = s.app.arrangement()) A->webShows(fRuns, fOpen, !fLive, volume());
}

void Web::readState() {  // "open", "away", "none", and "small" while the small video floats (programs/fortuan-web-window.c)
  std::ifstream f(fDir + "/state");
  std::string word, small;
  f >> word >> small;
  const int gets = word == "get" ? std::atoi(small.c_str()) : -1;
  if (gets >= 0 && (fGets < 0 || gets / 10 != fGets / 10))
    s.app.ui().notify("web get", gets >= 100 ? "Opening Firefox" : "Getting Firefox from Mozilla: " + std::to_string(gets) + " %", 0, {}, 0);
  if (gets < 0 && fGets >= 0) s.app.ui().dropNote("web get");
  fGets = gets;
  if (word == "failed") {
    std::string why;
    std::getline(f, why);
    s.app.ui().notify("web get", "No Firefox yet. " + small + why, 2, {{"Try again", [this] { press(); }}, {"Close", [] {}}}, 30);
  }
  fOpen = word == "open";
  fSmall = small == "small";
  fRuns = fOpen || fSmall || word == "away";
  al::WebIn::get().on(fRuns);
  if (!fRuns) fPaused = false;
  if (fRuns && fLive) tool("close");  // it was still starting when Live went on
  show();
}

void Web::step() {
  if (!fThere) return;
  ui::ArrangeScreen* A = s.app.arrangement();
  const bool live = A && A->livePlay().on(), playing = A && A->playing();
  if (live != fLive) {
    fLive = live;
    if (live && fRuns) tool("close");
    show();
  }
  if (fWaits && !s.onStage()) lookDownloads();
  if (playing == fPlaying) return;
  fPlaying = playing;
  if (!fRuns || live) return;
  if (playing && s.app.frame().prefs.flag("web.pause")) { fPaused = true; tool("pause"); }
  else if (!playing && fPaused) { fPaused = false; tool("resume"); }
}

// ------------------------------------------------------------------------------------------------- downloads
// Firefox writes into "name.xyz.part" and renames it when it is complete; the empty file of the final name comes first
void Web::lookDownloads() {
  if ((fWaits = s.onStage())) return;  // step() looks again
  std::vector<std::string> now, fresh;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(fDown, ec)) {
    std::error_code no;
    const std::string p = e.path().string(), n = nameOf(p);
    if (n[0] == '.' || (n.size() > 5 && n.compare(n.size() - 5, 5, ".part") == 0) || !e.is_regular_file(no) || e.file_size(no) == 0) continue;
    now.push_back(p);
    if (std::find(fSeen.begin(), fSeen.end(), p) == fSeen.end()) fresh.push_back(p);
  }
  fSeen = std::move(now);
  for (const std::string& p : fresh) arrived(p);
}

void Web::arrived(const std::string& p) {
  const Kind k = kindOf(p, false);
  if (k == Kind::Sound) into(p, "samples", "Hear", &Web::hear);
  else if (k == Kind::Song) into(p, "songs", "Open", &Web::openSong);
  else if (k == Kind::Plugin || archive(nameOf(p))) runTool({systemTool("plugins"), "look", p}, false, [this, p](bool, std::string out) { looked(p, out); });
  else s.app.ui().notify(nameOf(p) + " is in Downloads", 1);
}

void Web::looked(const std::string& p, const std::string& out) {
  bool ok = false;
  const size_t at = out.rfind("{\"");
  const Json j = Json::parse(at == std::string::npos ? "" : out.substr(at), &ok);
  if (!ok) { s.app.ui().notify(nameOf(p) + " is in Downloads", 1); return; }
  std::vector<std::string> plugs;
  if (const Json* v = j.find("plugins")) for (const Json& n : v->a) plugs.push_back(n.str());
  if (!plugs.empty()) {  // nothing is installed without asking
    const std::string t = plugs.size() == 1 ? plugs[0] + " is a plug-in. Add it?" : nameOf(p) + " holds " + many((int)plugs.size(), "plug-in", "plug-ins") + ". Add them?";
    s.app.ui().notify("download " + p, t, 0, {{"Add", [this, p] { s.addPlugins({p}); }}, {"Not now", [] {}}}, 60);
    return;
  }
  const int sounds = (int)j.getNum("sounds"), songs = (int)j.getNum("songs");
  if (!sounds && !songs) { s.app.ui().notify(nameOf(p) + " is in Downloads", 1); return; }
  runTool({systemTool("plugins"), "unpack", p, folder("samples"), folder("songs")}, false, [this, p, sounds, songs](bool good, std::string) {
    if (!good) { s.app.ui().notify(nameOf(p) + " could not be unpacked. It is in Downloads", 2); return; }
    std::string t;
    if (sounds) t = many(sounds, "sound is", "sounds are") + " in Samples";
    if (songs) t += (t.empty() ? "" : ", ") + many(songs, "song is", "songs are") + " in Songs";
    s.app.ui().notify("download " + p, t, 1, {{"Show", [this, sounds] { openFiles(s, folder(sounds ? "samples" : "songs")); }}, {"Close", [] {}}}, 12);
    filesChanged(s, true);
  });
}

void Web::into(const std::string& p, const std::string& id, const std::string& press, void (Web::*then)(const std::string&)) {
  std::error_code ec;
  const fs::path from(p), dir(folder(id));
  fs::path to = dir / from.filename();
  for (int i = 2; fs::exists(to, ec) && i < 1000; ++i) to = dir / (from.stem().string() + " " + std::to_string(i) + from.extension().string());
  fs::rename(from, to, ec);  // the same disk: both lie in the home folder
  if (ec) { s.app.ui().notify(nameOf(p) + " is in Downloads", 1); return; }
  s.app.ui().notify("download " + p, nameOf(to.string()) + " is in " + dir.filename().string(), 1, {{press, [this, then, t = to.string()] { (this->*then)(t); }}, {"Close", [] {}}}, 12);
  filesChanged(s, true);
}
void Web::hear(const std::string& p) { s.app.hearFile(p); }
void Web::openSong(const std::string& p) { if (s.app.frame().openProject) s.app.frame().openProject(p); }

}  // namespace fn::os
