// Fortuan Native on Fortuan OS: see system.h.
#include "os/system.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>

#include "core/app_core.h"
#include "files/files.h"
#include "os/files_window.h"
#include "os/input.h"
#include "os/radio.h"
#include "os/status.h"
#include "platform/linux/main_thread.h"
#include "rest/rest_util.h"

namespace fn::os {
namespace fs = std::filesystem;
using frame::Json;

class SongWatch {
 public:
  SongWatch(const std::string& dir, std::function<void()> f) : fF(std::move(f)) {
    if (pipe2(fStop, O_CLOEXEC)) return;
    fT = std::thread([this, dir] {
      const int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
      if (fd < 0) return;
      inotify_add_watch(fd, dir.c_str(), IN_CLOSE_WRITE | IN_MOVED_TO | IN_ONLYDIR);
      bool hit = false;
      for (;;) {
        pollfd p[2] = {{fd, POLLIN, 0}, {fStop[0], POLLIN, 0}};
        const int n = poll(p, 2, hit ? 4000 : -1);  // four quiet seconds after the last change: the save is over
        if (p[1].revents) break;
        if (n == 0) { hit = false; fF(); continue; }
        if (n < 0 && errno != EINTR) break;
        char b[4096];
        while (::read(fd, b, sizeof b) > 0) hit = true;
      }
      close(fd);
    });
  }
  ~SongWatch() {
    if (fT.joinable()) { [[maybe_unused]] auto n = write(fStop[1], "x", 1); fT.join(); }
    for (int f : fStop) if (f >= 0) close(f);
  }

 private:
  std::function<void()> fF;
  int fStop[2] = {-1, -1};
  std::thread fT;
};

namespace {
std::string count(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }
struct Seen { int songs = 0, sounds = 0, plugins = 0; std::vector<std::string> fresh; };
Seen lookOver(const std::string& root) {  // four folders deep at most, so a full disk does not take minutes
  Seen s;
  std::set<std::pair<std::string, uintmax_t>> have;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(folder("songs"), fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
    if (std::error_code no; it->is_regular_file(no)) have.insert({it->path().filename().string(), it->file_size(no)});
  int n = 0;
  std::error_code e2;
  for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, e2), end; !e2 && it != end && ++n < 40000; it.increment(e2)) {
    std::error_code no;
    const std::string name = it->path().filename().string();
    const bool dir = it->is_directory(no);
    if (!name.empty() && (name[0] == '.' || name[0] == '$')) { if (dir) it.disable_recursion_pending(); continue; }
    if (dir && (it.depth() >= 4 || name == "Fortuan second copy")) it.disable_recursion_pending();
    const Kind k = kindOf(it->path().string(), dir);
    if (k == Kind::Plugin) { ++s.plugins; if (dir) it.disable_recursion_pending(); }
    else if (k == Kind::Sound) ++s.sounds;
    else if (k == Kind::Song) { ++s.songs; if (!have.count({name, it->file_size(no)})) s.fresh.push_back(it->path().string()); }
  }
  return s;
}
}  // namespace

Added readAdded(const std::string& out) {
  Added a;
  const size_t at = out.rfind("{\"");  // the last line; before it may stand what a program said
  bool ok = false;
  const Json j = Json::parse(at == std::string::npos ? "" : out.substr(at), &ok);
  if (!ok) { a.why = out.empty() ? "It did not work" : out.substr(0, 200); return a; }
  if (const Json* v = j.find("added")) for (const Json& n : v->a) a.names.push_back(n.str());
  a.why = j.get("why");
  return a;
}

System::System(AppCore& a) : app(a), drives(stateDir() + "/drives", [this] { platform::onMain([this] { drives.pump(); }); }),
                             copier([this] { platform::onMain([this] { copier.pump(); filesChanged(*this, false); }); }) {
  makeFolders();
  frame::Prefs& P = app.frame().prefs;
  P.define("os.second", Json(std::string()));
  if (P.text("project.folder").empty()) P.set("project.folder", Json(folder("songs")));
  drives.onChange = [this] { filesChanged(*this, true); };
  drives.onCame = [this](const Drive& d) { came(d); };
  drives.onGone = [this](const Drive& d) {
    app.ui().dropNote("drive " + d.part);
    fLater.erase(std::remove_if(fLater.begin(), fLater.end(), [&](const Drive& o) { return o.part == d.part; }), fLater.end());
  };
  fWatch = std::make_unique<SongWatch>(folder("songs"), [this] { platform::onMain([this] { fCopyDue = true; pump(); }); });
  frame::CommandDef c;
  c.id = "os.files";
  c.title = "Files";
  c.group = "File";
  c.keywords = "drive usb stick copy eject folder songs samples exports";
  c.run = [this] { openFiles(*this); };
  app.frame().cmds.add(c);
  c.id = "os.share";
  c.title = "Other Mac or phone…";
  c.keywords = "wifi finder share send receive iphone network";
  c.run = [this] { openShare(); };
  app.frame().cmds.add(c);
  c.id = "os.shelf";
  c.title = "Free plug-ins…";
  c.keywords = "vst clap get download surge install";
  c.run = [this] { openShelf(); };
  app.frame().cmds.add(c);
  app.frame().cmds.install(app.ui());
  windowsWords();
  readShare();
  fCopyDue = !second().empty();
  fRadio = std::make_unique<Radio>(*this);
  fInput = std::make_unique<Input>(*this);
  fStatus = std::make_unique<Status>(*this);
}
System::~System() = default;

void System::look() { fInput->look(); fStatus->look(); }

bool System::onStage() const {
  ui::ArrangeScreen* A = app.arrangement();
  return (A && A->livePlay().on()) || app.fileServices().recording();
}

void System::pump() {
  if (!fCopyDue && fLater.empty() && !sharing()) return;
  if (onStage()) {
    if (sharing()) setSharing(false, [this](std::string) { app.ui().notify("Sharing is off while Live is on", 0); });
    return;
  }
  for (const Drive& d : std::exchange(fLater, {})) came(d);
  if (fCopyDue && !fCopyRuns) { fCopyDue = false; copySecond(false); }
}

// ------------------------------------------------------------------------------------------------- drives
void System::came(const Drive& d) {
  if (onStage()) { fLater.push_back(d); return; }
  if (!d.open()) { app.ui().notify(d.name + " does not open. " + d.why, 2); return; }
  if (d.shared) return;
  card(d);
  if (!second().empty() && d.uuid == second()) copySecond(true);
}

void System::card(const Drive& d) {
  std::thread([this, d] {
    auto s = std::make_shared<Seen>(lookOver(d.path));
    platform::onMain([this, d, s] {
      if (!drives.of(d.path)) return;  // it is gone already
      if (onStage()) { fLater.push_back(d); return; }
      std::string t = d.name + ": ";
      std::vector<std::string> parts;
      if (s->songs) parts.push_back(count(s->songs, "song", "songs") + (s->fresh.empty() ? "" : s->fresh.size() == (size_t)s->songs ? ", new here" : ", " + std::to_string(s->fresh.size()) + " new"));
      if (s->sounds) parts.push_back(count(s->sounds, "sound", "sounds"));
      if (s->plugins) parts.push_back(count(s->plugins, "plug-in", "plug-ins"));
      if (parts.empty()) parts.push_back("nothing for Fortuan");
      for (size_t i = 0; i < parts.size(); ++i) t += (i ? " · " : "") + parts[i];
      t += " · " + sizeText(roomOf(d.path).free) + " free" + (d.write ? "" : ". Can only be read");
      std::vector<ui::Window::NoteButton> b;
      b.push_back({"Open", [this, p = d.path] { openFiles(*this, p); }});
      if (!s->fresh.empty()) b.push_back({s->fresh.size() == 1 ? "Copy new song" : "Copy new songs", [this, f = s->fresh] {
        copier.copy(f, folder("songs"), Copier::Taken::Beside, [this](Copier::Result r) {
          app.ui().notify(r.err.empty() ? count(r.copied, "song", "songs") + " copied to Songs" : "Songs could not be copied: " + r.err, r.err.empty() ? 1 : 3);
          filesChanged(*this, true);
        });
      }});
      b.push_back({"Close", [] {}});
      app.ui().notify("drive " + d.part, t, 0, std::move(b), 20);
    });
  }).detach();
}

void System::eject(const Drive& d) {
  if (copier.busy()) { app.ui().notify("Something is still being copied", 2); return; }
  app.ui().dropNote("drive " + d.part);
  if (app.arrangement()) app.arrangement()->engine().previewStop();
  runTool({systemTool("drives"), "eject", d.part}, true, [this, n = d.name](bool ok, std::string why) {
    app.ui().notify(ok ? "You can pull out " + n + " now" : n + " can't be pulled out yet: " + (why.empty() ? "it is in use" : why), ok ? 1 : 3);
  });
}

// ------------------------------------------------------------------------------------------------- the second copy
std::string System::second() const { return app.frame().prefs.text("os.second"); }
void System::setSecond(const std::string& uuid) {
  app.frame().prefs.set("os.second", Json(uuid));
  if (!uuid.empty()) copySecond(true);
}
void System::copySecond(bool say) {
  const Drive* d = nullptr;
  for (const Drive& x : drives.list()) if (x.open() && x.write && !x.uuid.empty() && x.uuid == second()) d = &x;
  if (!d) return;
  if (onStage() || fCopyRuns) { fCopyDue = true; return; }
  std::vector<std::string> from;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(folder("songs"), ec)) if (const std::string n = e.path().filename().string(); n[0] != '.' && !(n.size() > 5 && n.compare(n.size() - 5, 5, ".part") == 0)) from.push_back(e.path().string());
  if (from.empty()) return;
  fCopyRuns = true;
  copier.copy(std::move(from), d->path + "/Fortuan second copy/Songs", Copier::Taken::Newer, [this, say, n = d->name](Copier::Result r) {
    fCopyRuns = false;
    if (!r.err.empty()) app.ui().notify("Second copy on " + n + " stopped: " + r.err, 3);
    else if (r.copied) app.ui().notify("Second copy on " + n + ": " + count(r.copied, "song", "songs") + " copied", 1);
    else if (say) app.ui().notify("Second copy on " + n + " is up to date", 1);
    pump();
  });
}

// ------------------------------------------------------------------------------------------------- files
void System::openItem(const Item& i) {
  const Drive* d = drives.of(i.path);
  if (i.kind == Kind::Song) {
    if (!d || !d->shared) { if (app.frame().openProject) app.frame().openProject(i.path); return; }
    copier.copy({i.path}, folder("songs"), Copier::Taken::Beside, [this, i](Copier::Result r) {
      const std::string at = !r.made.empty() ? r.made[0] : r.same ? folder("songs") + "/" + i.name : "";
      if (at.empty()) app.ui().notify("Song could not be copied: " + r.err, 3);
      else { app.ui().notify("Copied to Songs. Copy it back when you are done", 0); if (app.frame().openProject) app.frame().openProject(at); }
    });
  } else if (i.kind == Kind::Sound) app.hearFile(i.path);
  else if (i.kind == Kind::Plugin && d) addPlugins({i.path});
}
void System::addSound(const std::string& path) {
  if (!app.arrangement() || !app.arrangement()->song() || app.noSong()) { app.ui().notify("Open a song first", 2); return; }
  app.placeSound(path, app.arrangement()->selTrack, app.arrangement()->cursor());
}

void System::copyItems(const std::vector<Item>& v, const std::string& to, bool here, std::function<void(const std::vector<std::string>&)> made) {
  std::vector<std::string> plugs;
  std::vector<std::pair<std::string, std::vector<std::string>>> go;
  const bool plugFolder = here && to.compare(0, folder("plugins").size(), folder("plugins")) == 0;
  for (const Item& i : v) {
    const std::string x = fs::path(i.path).extension().string();
    if (here && (i.kind == Kind::Plugin || (plugFolder && i.kind != Kind::Song && i.kind != Kind::Sound))) { plugs.push_back(i.path); continue; }
    const std::string at = plugFolder ? folderFor(i.kind) : to;
    if (go.empty() || go.back().first != at) go.push_back({at, {}});
    go.back().second.push_back(i.path);
  }
  if (!plugs.empty()) addPlugins(plugs);
  for (auto& [at, from] : go)
    copier.copy(from, at, Copier::Taken::Beside, [this, made, at = at](Copier::Result r) {
      const std::string where = fs::path(at).filename().string();
      if (!r.err.empty()) app.ui().notify("Copying to " + where + " stopped: " + r.err, 3);
      else if (r.copied) app.ui().notify(count(r.copied, "file", "files") + " copied to " + where, 1);
      else if (r.same) app.ui().notify("Already in " + where, 0);
      filesChanged(*this, true);
      if (made && !r.made.empty()) made(r.made);
    });
  filesChanged(*this, false);
}

// ------------------------------------------------------------------------------------------------- plug-ins
void System::plugsChanged() { app.plugins().look([](const std::string&) {}); }
void System::addPlugins(const std::vector<std::string>& paths) {
  std::vector<std::string> a = {systemTool("plugins"), "add"};
  a.insert(a.end(), paths.begin(), paths.end());
  app.ui().notify("Adding plug-ins…", 0);
  runTool(a, false, [this](bool, std::string out) {
    const Added r = readAdded(out);
    if (!r.names.empty()) {
      std::string n = r.names[0];
      if (r.names.size() > 1) n = count((int)r.names.size(), "plug-in", "plug-ins");
      app.ui().notify(n + (r.names.size() > 1 ? " are" : " is") + " here now", 1);
      plugsChanged();
    }
    if (!r.why.empty()) app.ui().notify(r.why, 2);
    filesChanged(*this, true);
  });
}
bool System::windowsPlugins() const {
  std::error_code ec;
  const char* h = std::getenv("HOME");
  return fs::exists(fs::path(h ? h : "") / ".local/share/fortuan-windows/on", ec);
}

void System::windowsWords() const {
  if (!windowsPlugins()) return;
  const std::string w = std::string(std::getenv("HOME")) + "/.local/share/fortuan-windows", path = std::getenv("PATH") ? std::getenv("PATH") : "/usr/bin:/bin";
  setenv("WINEPREFIX", (w + "/prefix").c_str(), 1);
  setenv("WINELOADER", (w + "/wine/bin/wine").c_str(), 1);
  setenv("WINEDEBUG", "-all", 1);
  setenv("WINEDLLOVERRIDES", "winemenubuilder.exe=d;mscoree=d;mshtml=d", 1);
  if (path.find(w) == std::string::npos) setenv("PATH", (w + "/wine/bin:" + w + "/yabridge:" + path).c_str(), 1);
}

// ------------------------------------------------------------------------------------------------- another Mac, a phone
void System::readShare() {
  std::ifstream f(stateDir() + "/share.json");
  std::stringstream s;
  s << f.rdbuf();
  bool ok = false;
  fShare = Json::parse(s.str(), &ok);
  if (!ok) fShare = Json::object();
}
void System::setSharing(bool on, std::function<void(std::string)> done) {
  if (on && onStage()) { if (done) done("Not while Live is on"); return; }
  if (!on) fShare = Json::object();
  runTool({systemTool("share"), on ? "on" : "off"}, true, [this, done](bool ok, std::string out) {
    readShare();
    filesChanged(*this, true);
    if (done) done(ok ? "" : out.empty() ? "It could not be switched on" : out);
  });
}

}  // namespace fn::os
