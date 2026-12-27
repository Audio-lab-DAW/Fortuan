// Fortuan Native on Fortuan OS (os/): the Files window, opening and saving with a place, the card of a drive, the second copy,
// what waits in Live, free plug-ins and sharing. Pretend drives in a folder, pretend system tools, the whole app around it.
//   fortuan_native_os_test --out DIR [--theme NAME]     (exit 0 = every check passed)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../common/web_in.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "os/ask.h"
#include "os/files_window.h"
#include "os/system.h"
#include "platform/fontmgr.h"
#include "platform/linux/main_thread.h"
#include "rest/rest_util.h"

namespace fs = std::filesystem;
using namespace fn;

static std::mutex gM;
static std::vector<std::function<void()>> gCalls;
void fn::platform::onMain(std::function<void()> f) { std::lock_guard g(gM); gCalls.push_back(std::move(f)); }

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir, trashed;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  bool moveToTrash(const std::string& p) override { trashed = p; return fs::remove_all(p) > 0; }
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};
void put(const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
std::string got(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

struct Rig {
  std::string out;
  fs::path base, home, state, media, tools;
  TestHost host;
  std::unique_ptr<AppCore> app;
  std::unique_ptr<os::System> sys;
  sk_sp<SkSurface> surf;
  double now = 0;
  static constexpr int W = 1280, H = 860;
  Rig(const std::string& o, const std::string& theme) : out(o), base(fs::absolute(o) / "world"), home(base / "home"), state(base / "run"), media(base / "media"), tools(base / "tools") {
    fs::remove_all(base);
    for (const auto& d : {home, state / "drives", media, tools}) fs::create_directories(d);
    setenv("HOME", home.c_str(), 1);
    setenv("FORTUAN_SYSTEM", "1", 1);
    setenv("FORTUAN_OS_STATE", state.c_str(), 1);
    setenv("FORTUAN_OS_TOOLS", tools.c_str(), 1);
    fs::create_directories(base / "user");
    setenv("XDG_RUNTIME_DIR", (base / "user").c_str(), 1);
    // the web: "open" starts it, or puts it away, as the real one does; the rest is written down
    tool("web", "d=" + (base / "user/fortuan-web").string() + "; echo \"$1\" >> " + (base / "web").string() + "; say() { echo \"$1\" > $d/s.new; mv $d/s.new $d/state; }; "
                "case $1 in open) case $(cat $d/state 2>/dev/null) in open) say 'away small';; *) say open;; esac;; close) say none;; esac");
    tool("drives", "echo \"$@\" >> " + (base / "asked").string() + "; rm -f " + (state / "drives").string() + "/$2.json");
    tool("plugins", "case $1 in shelf) echo '[{\"id\":\"a\",\"name\":\"Surge XT\",\"maker\":\"Surge Synth Team\",\"what\":\"Large hybrid synth with many oscillators\",\"licence\":\"GPL-3.0\",\"here\":true},"
                    "{\"id\":\"b\",\"name\":\"QDelay\",\"maker\":\"Tilr\",\"what\":\"Two delays with much to shape\",\"licence\":\"GPL-3.0\",\"here\":false}]';; get) echo '{\"part\": 0.5}'; echo '{\"added\": [\"QDelay\"], \"why\": \"\"}';;"
                    " look) case $2 in *Kit*) echo '{\"plugins\": [], \"sounds\": 24, \"songs\": 0}';; *) echo '{\"plugins\": [\"OB-Xf\"], \"sounds\": 0, \"songs\": 0}';; esac;; unpack) mkdir -p \"$3/Kit\"; echo '{\"why\": \"\"}';;"
                    " add) shift; for f; do cp -r \"$f\" " + (home / "Plug-ins").string() + "/; done; echo '{\"added\": [\"Gain\"], \"why\": \"\"}';; esac");
    tool("share", "if [ $1 = on ]; then echo '{\"on\":1,\"name\":\"Fortuan OS\",\"user\":\"fortuan\",\"password\":\"abcd2345ef\",\"address\":\"smb://192.168.1.20/Fortuan\",\"page\":\"http://192.168.1.20:8080/k7m2pq\"}' > " +
                      (state / "share.json").string() + "; else rm -f " + (state / "share.json").string() + "; fi");
    host.dir = (base / "settings").string();
    fs::create_directories(host.dir);
    app = std::make_unique<AppCore>(host, 0, false);
    if (!theme.empty()) app->frame().prefs.set("look.theme", frame::Json(theme));
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
    app->showArrangement(true);
    sys = std::make_unique<os::System>(*app);
    settle(.3);
  }
  ~Rig() { sys.reset(); app->frame().shutdown(); }
  void tool(const std::string& n, const std::string& sh) { put(tools / n, "#!/bin/sh\n" + sh + "\n"); chmod((tools / n).c_str(), 0755); }
  void drive(const std::string& part, const std::string& name, bool write = true, bool shared = false, const std::string& why = "") {
    if (why.empty()) fs::create_directories(media / name);
    std::string j = "{\"part\":\"" + part + "\",\"disk\":\"" + part.substr(0, 3) + "\",\"name\":\"" + name + "\",\"path\":\"" + (why.empty() ? (media / name).string() : "") + "\",\"kind\":\"exfat\",\"uuid\":\"U-" + name +
                    "\",\"size\":64000000000,\"write\":" + (write ? "true" : "false") + ",\"shared\":" + (shared ? "true" : "false") + ",\"why\":\"" + why + "\"}";
    put(state / ("new-" + part), j);
    fs::rename(state / ("new-" + part), state / "drives" / (part + ".json"));
  }
  void frame() {
    now += 1 / 60.0;
    std::vector<std::function<void()>> c;
    { std::lock_guard g(gM); c.swap(gCalls); }
    for (auto& f : c) f();
    if (!app->needsFrame(now)) return;
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now);
    app->frameDone({2.0, -1, 1000 / 60.0});
  }
  void settle(double s = .3) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  bool until(const std::function<bool()>& f, double most = 8) {  // real time: threads and programs answer
    for (const auto t0 = std::chrono::steady_clock::now(); std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < most;) {
      frame();
      if (f()) { settle(.1); return true; }
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    return false;
  }
  void png(const std::string& n) { settle(.3); SkPixmap pm; SkFILEWStream f((out + "/" + n + ".png").c_str()); if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {}); }
  void ev(PointerEvent::Kind k, SkPoint p, int button = 0, int clicks = 1) { app->pointer({k, p.x(), p.y(), button, clicks, 0}); settle(.04); }
  void click(SkPoint p, int button = 0, int times = 1) {
    ev(PointerEvent::Move, p);
    for (int k = 1; k <= times; ++k) { ev(PointerEvent::Down, p, button, k); ev(PointerEvent::Up, p, button, k); }
    settle(.15);
  }
  ui::View* in(ui::View* v, const std::string& t, bool part) {
    if (v->hidden()) return nullptr;
    if (const std::string d = v->describe(); d == t || (part && d.find(t) != std::string::npos)) return v;
    for (auto& k : v->children()) if (ui::View* r = in(k.get(), t, part)) return r;
    return nullptr;
  }
  ui::View* find(const std::string& t, bool part = false) {
    auto L = app->ui().layers();
    for (size_t i = L.size(); i-- > 0;) if (ui::View* r = in(L[i], t, part)) return r;
    return nullptr;
  }
  ui::View* last(ui::View* v, const std::string& t) {
    if (v->hidden()) return nullptr;
    for (size_t i = v->children().size(); i-- > 0;) if (ui::View* r = last(v->children()[i].get(), t)) return r;
    return v->describe() == t ? v : nullptr;
  }
  bool press(const std::string& t, int button = 0) {  // the last one of this name: "Save" is the window's title, too
    ui::View* v = nullptr;
    auto L = app->ui().layers();
    for (size_t i = L.size(); i-- > 0 && !v;) v = last(L[i], t);
    if (!v) { check(false, "there is \"" + t + "\""); return false; }
    const SkRect r = v->winRect();
    click({r.centerX(), r.centerY()}, button);
    return true;
  }
  bool says(const std::string& t) { return until([&] { return find(t, true) != nullptr; }); }
  os::FileList* list(bool here) { return static_cast<os::FileList*>(find(here ? "this system" : "drive")); }
  bool has(os::FileList* l, const std::string& n) { return l && until([&] { for (auto& i : l->items()) if (i.name == n) return true; return false; }, 3); }
  SkPoint row(os::FileList* l, const std::string& n) {
    for (size_t i = 0; i < l->items().size(); ++i) if (l->items()[i].name == n) return {l->listRect().left() + 60, l->listRect().top() + 12 + 24 * (float)i};
    return {-1, -1};
  }
};

void run(Rig& r) {
  // ---- the ready-made folders
  for (const char* f : {"Songs", "Samples", "Recordings", "Exports", "Plug-ins"}) check(fs::is_directory(r.home / f), std::string("ready-made folder ") + f);
  check(fs::equivalent(r.home / ".vst3", r.home / "Plug-ins") && fs::equivalent(r.home / ".clap", r.home / "Plug-ins"), "plug-ins are looked for in Plug-ins");
  put(r.home / "Songs/Night train.421", "song one");
  put(r.home / "Songs/Harbour.421", "song two, longer");
  put(r.home / "Exports/Harbour mix.wav", std::string(4000, 'w'));

  // ---- a drive comes
  put(r.media / "TOUR/Set/New one.421", "new song");
  put(r.media / "TOUR/Set/Harbour.421", "song two, longer");
  put(r.media / "TOUR/Kick.wav", std::string(300000, 'k'));
  put(r.media / "TOUR/Gain.clap", "plug");
  put(r.media / "TOUR/.hidden", "x");
  r.drive("sdb1", "TOUR");
  check(r.says("TOUR: 2 songs, 1 new · 1 sound · 1 plug-in"), "the card says what is on the drive");
  r.png("1-card");
  r.press("Copy new song");
  check(r.until([&] { return got(r.home / "Songs/New one.421") == "new song"; }), "the new song is in Songs");
  check(!fs::exists(r.home / "Songs/Harbour 2.421"), "the song that is here already was not copied again");

  // ---- the Files window
  r.app->frame().cmds.run("os.files");
  r.settle();
  os::FileList *L = r.list(true), *R = r.list(false);
  check(L && R, "Files has two sides");
  if (!L || !R) return;
  check(r.has(L, "Night train.421") && L->canWrite(), "Songs at the left");
  check(r.has(R, "Kick.wav") && R->items()[0].name == "Set" && R->items().size() == 3, "the drive at the right, folders first, no hidden files");
  r.click(r.row(R, "Kick.wav"));
  check(R->picked().size() == 1 && R->picked()[0].name == "Kick.wav", "a click selects");
  r.png("2-files");
  r.press("Samples");
  check(r.until([&] { return L->dir() == (r.home / "Samples").string(); }), "a place opens");
  r.press("Copy to this system");
  check(r.until([&] { return got(r.home / "Samples/Kick.wav").size() == 300000; }) && r.has(L, "Kick.wav"), "copied to this system, and shown");
  R->pick((r.media / "TOUR/Gain.clap").string());
  r.press("Copy to this system");
  check(r.until([&] { return fs::exists(r.home / "Plug-ins/Gain.clap"); }) && !fs::exists(r.home / "Samples/Gain.clap"), "a plug-in goes to Plug-ins whatever is open");
  r.click(r.row(R, "Set"), 0, 2);
  check(r.until([&] { return R->dir() == (r.media / "TOUR/Set").string(); }) && r.has(R, "New one.421"), "a double click opens a folder");
  R->up();
  r.press("Songs");
  check(r.has(L, "Night train.421") && r.has(R, "Kick.wav"), "back to Songs and up again");
  {  // drag from left to right
    const SkPoint a = r.row(L, "Night train.421"), b{R->listRect().centerX(), R->listRect().bottom() - 30};
    r.ev(PointerEvent::Move, a); r.ev(PointerEvent::Down, a);
    for (int i = 1; i <= 10; ++i) r.ev(PointerEvent::Move, {a.x() + (b.x() - a.x()) * i / 10, a.y() + (b.y() - a.y()) * i / 10});
    r.png("3-drag");
    r.ev(PointerEvent::Up, b);
    check(r.until([&] { return got(r.media / "TOUR/Night train.421") == "song one"; }), "a drag copies to the drive");
  }
  r.has(R, "Night train.421");
  r.click(r.row(L, "Night train.421"), 1);
  r.png("4-menu");
  check(r.find("Rename…") && r.find("Move to trash") && r.find("Open song"), "the menu of a file");
  r.app->key({true, false, Key::Escape, 0});
  r.settle();

  // ---- the second copy
  r.press("Second copy of my songs here");
  const fs::path sec = r.media / "TOUR/Fortuan second copy/Songs";
  check(r.until([&] { return fs::exists(sec / "Harbour.421") && fs::exists(sec / "New one.421"); }), "the second copy is written at once");
  put(r.home / "Songs/Harbour.421", "song two, changed now");
  check(r.until([&] { return got(sec / "Harbour.421") == "song two, changed now"; }, 12), "a changed song follows by itself");
  r.press("Second copy of my songs here");
  check(r.sys->second().empty(), "and it can be switched off");

  // ---- the part shared with macOS, a drive that only reads, one that does not open
  r.drive("nvme0n1p5", "Shared with macOS", true, true);
  put(r.media / "Shared with macOS/From Mac.421", "mac song");
  check(r.until([&] { return r.sys->drives.list().size() == 2; }) && r.find("Shared with macOS"), "the shared part is a place");
  std::string opened;
  r.app->frame().openProject = [&](const std::string& p) { opened = p; };
  os::Item it;
  it.kind = os::Kind::Song; it.name = "From Mac.421"; it.path = (r.media / "Shared with macOS/From Mac.421").string();
  r.sys->openItem(it);
  check(r.until([&] { return opened == (r.home / "Songs/From Mac.421").string(); }) && got(opened) == "mac song", "a song from the shared part is copied, then opened");
  r.drive("sdc1", "Vault", false, false, "It is encrypted");
  check(r.says("Vault does not open. It is encrypted"), "a drive that does not open says why");
  fs::remove(r.state / "drives/sdc1.json");
  fs::remove(r.state / "drives/nvme0n1p5.json");
  r.until([&] { return r.sys->drives.list().size() == 1; });

  // ---- opening and saving
  std::vector<std::string> ans{"none"};
  auto done = [&](std::vector<std::string> v) { ans = std::move(v); };
  os::askPlace(*r.app, r.sys->drives, os::Ask::Save, "Night train.wav", done);
  r.settle(.4);
  r.png("5-save");
  auto* q = static_cast<os::FileList*>(r.in(r.app->ui().layers().back(), "drive", false));
  check(q && q->dir() == (r.home / "Exports").string(), "a mix is saved to Exports");
  r.press("Save");
  check(r.until([&] { return ans.size() == 1 && ans[0] == (r.home / "Exports/Night train.wav").string(); }, 2), "the name and the place come back");
  ans = {"none"};
  os::askPlace(*r.app, r.sys->drives, os::Ask::Save, "Harbour mix.wav", done);
  r.settle(.4);
  r.press("Save");
  check(ans.size() == 1 && ans[0] == "none" && r.find("Replace"), "it asks before a file is replaced");
  r.png("6-replace");
  r.press("Replace");
  check(r.until([&] { return ans.size() == 1 && ans[0] == (r.home / "Exports/Harbour mix.wav").string(); }, 2), "and replaces it after a yes");
  ans = {"none"};
  os::askPlace(*r.app, r.sys->drives, os::Ask::Open, "", done);
  r.settle(.4);
  r.png("7-open");
  r.app->key({true, false, Key::Escape, 0});
  r.settle();
  check(ans.empty(), "Escape gives nothing");

  // ---- free plug-ins, sharing
  r.press("Free plug-ins…");
  check(r.until([&] { return r.find("QDelay") != nullptr; }), "the shelf is there");
  r.png("8-shelf");
  r.press("Get");
  check(r.says("QDelay is here now"), "one is fetched");
  r.sys->openShelf();
  r.settle();
  r.press("Other Mac or phone…");
  r.press("Share over Wi-Fi");
  check(r.until([&] { return r.sys->sharing() && r.find("http://192.168.1.20:8080/k7m2pq"); }), "sharing shows its address");
  r.png("9-share");
  r.press("Share over Wi-Fi");
  check(r.until([&] { return !r.sys->sharing() && !fs::exists(r.state / "share.json"); }), "and goes off");
  r.sys->openShare();

  // ---- a drive goes
  R->go((r.media / "TOUR").string());
  r.sys->eject(r.sys->drives.list()[0]);
  check(r.says("You can pull out TOUR now") && got(r.base / "asked") == "eject sdb1\n", "a drive is closed before it is pulled out");
  check(r.until([&] { return R->dir().empty(); }), "its side is empty then");
  r.png("10-no-drive");
  os::openFiles(*r.sys);  // closes them
  r.settle();
}
// the web (os/web.cpp): its button, its sound beside the song, Play, Live, downloads
void web(Rig& r) {
  ui::ArrangeScreen* A = r.app->arrangement();
  auto asked = [&] { return got(r.base / "web"); };
  std::function<ui::View*(ui::View*)> tipped = [&](ui::View* v) -> ui::View* {
    if (v->hidden()) return nullptr;
    if (v->tip.rfind("Web: ", 0) == 0) return v;
    for (auto& k : v->children()) if (ui::View* x = tipped(k.get())) return x;
    return nullptr;
  };
  auto button = [&] { ui::View* v = tipped(r.app->ui().root()); return v ? SkPoint{v->winRect().centerX(), v->winRect().centerY()} : SkPoint{-1, -1}; };
  al::WebIn& in = al::WebIn::get();
  check(button().x() > 0, "the Web button stands in the top bar");
  check(fs::is_fifo(r.base / "user/fortuan-web/sound"), "the pipe for the web's sound is there before the web is");
  r.png("web-1-off");
  // the first time Firefox has to be fetched (web-get writes how far it is)
  auto state = [&](const std::string& t) { put(r.base / "user/fortuan-web/new", t + "\n"); fs::rename(r.base / "user/fortuan-web/new", r.base / "user/fortuan-web/state"); };
  state("get 42");
  check(r.says("Getting Firefox from Mozilla: 42 %"), "the first time it says how far it is");
  r.click(button());
  r.settle(.3);
  check(asked().empty(), "a press meanwhile asks for nothing twice");
  state("failed No connection. Is Wi-Fi on?");
  check(r.says("No Firefox yet. No connection. Is Wi-Fi on?") && !r.find("Getting Firefox", true), "why it did not come");
  r.png("web-0-failed");
  state("none");
  r.settle(.3);
  r.click(button());
  check(r.until([&] { return A->webOpen; }) && asked() == "open\n", "a click opens the web, and the button lights up");
  check(got(r.base / "user/fortuan-web/rate").size() > 3, "it is told how fast the sound card runs");
  r.png("web-2-open");
  {  // two seconds of a tone, as the sound server writes them; heard at the volume, and gone when the web is
    const int fd = ::open((r.base / "user/fortuan-web/sound").c_str(), O_WRONLY | O_NONBLOCK);
    std::vector<float> one(4096 * 2, .5f), l(512), rr(512);
    [[maybe_unused]] auto n = write(fd, one.data(), 28672);
    float* ch[2] = {l.data(), rr.data()};
    A->onWebVolume(1);
    in.pipeRate = 48000;
    for (int i = 0; i < 3; ++i) { std::fill(l.begin(), l.end(), .1f); std::fill(rr.begin(), rr.end(), .1f); in.mix(ch, 512, 48000); }
    check(std::abs(l[500] - .6f) < 1e-4 && std::abs(rr[500] - .6f) < 1e-4, "its sound is added to the song's");
    A->onWebVolume(0);
    for (int i = 0; i < 2; ++i) { std::fill(l.begin(), l.end(), .1f); in.mix(ch, 512, 48000); }
    check(std::abs(l[500] - .1f) < 1e-4, "at volume 0 only the song is left");
    ::close(fd);
  }
  r.click(button());
  check(r.until([&] { return !A->webOpen; }), "a second click puts it away");
  r.app->frame().cmds.run("project.newDefault");
  r.settle(.5);
  fs::remove(r.base / "web");
  A->play(0);
  check(r.until([&] { r.sys->played(); return asked() == "pause\n"; }), "the song plays: the video pauses");
  A->stop();
  check(r.until([&] { r.sys->played(); return asked() == "pause\nresume\n"; }), "the song stops: the video goes on");
  // downloads: Firefox writes into .part, and an empty file of the final name comes first
  const fs::path d = r.home / "Downloads";
  put(d / "Snare.wav", "");
  put(d / "Snare.a1.wav.part", "half");
  r.settle(.4);
  check(!fs::exists(r.home / "Samples/Snare.wav"), "a download on its way is left alone");
  put(d / "Snare.a1.wav.part", "whole");
  fs::rename(d / "Snare.a1.wav.part", d / "Snare.wav");
  check(r.says("Snare.wav is in Samples") && got(r.home / "Samples/Snare.wav") == "whole", "a sound goes to Samples");
  put(d / "Sunrise.421", "song");
  check(r.until([&] { return got(r.home / "Songs/Sunrise.421") == "song"; }), "a song goes to Songs");
  put(d / "Kit.zip", "zip");
  check(r.says("24 sounds are in Samples"), "a pack of sounds is unpacked there");
  put(d / "ob.zip", "zip");
  check(r.says("OB-Xf is a plug-in. Add it?") && !fs::exists(r.home / "Plug-ins/ob.zip"), "a plug-in is not added without a yes");
  r.png("web-3-ask");
  r.press("Add");
  check(r.until([&] { return fs::exists(r.home / "Plug-ins/ob.zip"); }), "and is after one");
  // Live
  fs::remove(r.base / "web");
  if (const song::Song* S = A->song(); S && !S->sections.empty()) A->livePlay().setOn(true, S->sections[0].start);
  else A->livePlay().setOn(true, 0);
  if (A->livePlay().on()) {
    r.sys->played();
    check(r.until([&] { return asked() == "close\n" && got(r.base / "user/fortuan-web/state") == "none\n"; }), "Live closes the web");
    r.click(button());
    r.settle(.3);
    check(asked() == "close\n", "and it does not open while Live is on");
    A->livePlay().setOn(false, 0);
    r.sys->played();
  } else check(false, "Live could not be switched on here");
}

}  // namespace

int main(int argc, char** argv) {
  std::string out = "os-out", theme;
  for (int i = 1; i + 1 < argc; ++i) {
    if (!std::strcmp(argv[i], "--out")) out = argv[++i];
    else if (!std::strcmp(argv[i], "--theme")) theme = argv[++i];
  }
  fs::create_directories(out);
  Rig r(out, theme);
  run(r);
  web(r);
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  std::fflush(nullptr);
  _exit(gFails ? 1 : 0);
}
