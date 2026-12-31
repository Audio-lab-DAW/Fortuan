// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS (os/): the Files window, opening and saving with a place, the card of a drive, the second copy,
// what waits in Live, free plug-ins and sharing. Pretend drives in a folder, pretend system tools, the whole app around it.
//   fortuan_native_os_test --out DIR [--theme NAME]     (exit 0 = every check passed)
#include <fcntl.h>
#include <sys/mman.h>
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
#include "core/sound_page.h"
#include "core/ui/widgets.h"
#include "frame/settings.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "os/accents.h"
#include "os/ask.h"
#include "os/files_window.h"
#include "os/input.h"
#include "os/pointer_theme.h"
#include "os/outputs.h"
#include "os/radio.h"
#include "os/screens.h"
#include "os/first.h"
#include "os/status.h"
#include "os/system.h"
#include "out-ring.h"
#include "platform/fontmgr.h"
#include "platform/linux/glide.h"
#include "platform/linux/pointer_life.h"
#include "platform/linux/shake.h"
#include "platform/linux/main_thread.h"
#include "rest/rest_util.h"
#include "song/song.h"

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
  Rig(const std::string& o, const std::string& theme, bool first = false) : out(o), base(fs::absolute(o) / "world"), home(base / "home"), state(base / "run"), media(base / "media"), tools(base / "tools") {
    fs::remove_all(base);
    for (const auto& d : {home, state / "drives", media, tools}) fs::create_directories(d);
    setenv("HOME", home.c_str(), 1);
    setenv("FORTUAN_SYSTEM", "1", 1);
    setenv("FORTUAN_OS_STATE", state.c_str(), 1);
    setenv("FORTUAN_OS_TOOLS", tools.c_str(), 1);
    fs::create_directories(base / "user");
    // the web: "open" starts it, or puts it away, as the real one does; the rest is written down
    tool("web", "d=" + (base / "fortuan-web").string() + "; echo \"$1\" >> " + (base / "web").string() + "; say() { echo \"$1\" > $d/s.new; mv $d/s.new $d/state; }; "
                "case $1 in open) case $(cat $d/state 2>/dev/null) in open) say 'away small';; *) say open;; esac;; close) say none;; esac");
    tool("drives", "echo \"$@\" >> " + (base / "asked").string() + "; rm -f " + (state / "drives").string() + "/$2.json");
    tool("plugins", "case $1 in shelf) echo '[{\"id\":\"a\",\"name\":\"Surge XT\",\"maker\":\"Surge Synth Team\",\"what\":\"Large hybrid synth with many oscillators\",\"licence\":\"GPL-3.0\",\"here\":true},"
                    "{\"id\":\"b\",\"name\":\"QDelay\",\"maker\":\"Tilr\",\"what\":\"Two delays with much to shape\",\"licence\":\"GPL-3.0\",\"here\":false}]';; get) echo '{\"part\": 0.5}'; echo '{\"added\": [\"QDelay\"], \"why\": \"\"}';;"
                    " look) case $2 in *Kit*) echo '{\"plugins\": [], \"sounds\": 24, \"songs\": 0}';; *) echo '{\"plugins\": [\"OB-Xf\"], \"sounds\": 0, \"songs\": 0}';; esac;; unpack) mkdir -p \"$3/Kit\"; echo '{\"why\": \"\"}';;"
                    " add) shift; for f; do cp -r \"$f\" " + (home / "Plug-ins").string() + "/; done; echo '{\"added\": [\"Gain\"], \"why\": \"\"}';; esac");
    tool("share", "if [ $1 = on ]; then echo '{\"on\":1,\"name\":\"Fortuan OS\",\"user\":\"fortuan\",\"password\":\"abcd2345ef\",\"address\":\"smb://192.168.1.20/Fortuan\",\"page\":\"http://192.168.1.20:8080/k7m2pq\"}' > " +
                      (state / "share.json").string() + "; else rm -f " + (state / "share.json").string() + "; fi");
    tool("pointer", "echo pointer >> " + (base / "told").string());
    tool("radio", "echo \"radio $@\" >> " + (base / "told").string() + "; cat \"" + base.string() + "/radio.$1.$2\" 2>/dev/null || cat " + (base / "radio").string());
    tool("fortuan-lock", "echo \"lock $@\" >> " + (base / "told").string() + "; [ \"$1\" = set ] && echo n > " + (home / ".fortuan-lock").string() + "; [ \"$1\" = forget ] && rm " + (home / ".fortuan-lock").string() + "; exit 0");
    put(base / "radio", R"({"wifi":{"there":true,"on":true,"now":"Home","address":"192.168.1.23","list":[{"name":"Home","signal":82,"lock":true,"company":false,"known":true,"now":true},{"name":"Studio","signal":60,"lock":true,"company":false,"known":true,"now":false},{"name":"Stage","signal":44,"lock":true,"company":false,"known":false,"now":false},{"name":"Bar","signal":20,"lock":false,"company":false,"known":false,"now":false}]},)"
                        R"("bt":{"there":true,"on":true,"list":[{"id":"AA:00:00:00:00:01","name":"Magic Keyboard","kind":"keys","known":false,"now":false,"battery":-1,"signal":-40},{"id":"AA:00:00:00:00:02","name":"Headphones","kind":"sound","known":true,"now":true,"battery":80,"signal":-60}]},"err":""})");
    tool("sound", "echo \"sound $@\" >> " + (base / "told").string() + "; [ \"$1\" = list ] && cat " + (base / "sound").string() + "; exit 0");
    put(base / "sound", R"({"quiet":false,"out":[{"id":"AMS24","name":"ZOOM AMS-24","usb":true,"mac":false,"eq":true,"now":true,"db":-3.00},{"id":"PCH","name":"HDA Intel PCH","usb":false,"mac":true,"eq":true,"now":false,"db":-9.00}]})");
    put(state / "disk/data/eq/PCH", "# MacBook speakers: Hz between woofers and tweeters\nsplit 2500\nend\n");
    tool("screens", "echo \"screens $@\" >> " + (base / "told").string());
    setenv("FORTUAN_OS_POWER", (base / "power").c_str(), 1);
    setenv("XDG_RUNTIME_DIR", base.c_str(), 1);
    battery(64, "Discharging");
    tool("settings", "echo \"$@\" >> " + (base / "told").string());
    FnInput in;
    fnInputUsual(&in);
    in.doubled[18] = 14;  // E
    in.doubled[20] = 3;
    put(state / "input", std::string(reinterpret_cast<const char*>(&in), sizeof in));
    put(state / "disk/data/settings.env", "KEYBOARD=ch\nKEYBOARD_VARIANT=fr_mac\nTIMEZONE=Europe/Zurich\nFANS=normal\n");
    host.dir = (base / "settings").string();
    fs::create_directories(host.dir);
    app = std::make_unique<AppCore>(host, 0, false);
    if (!theme.empty()) app->frame().prefs.set("look.theme", frame::Json(theme));
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
    app->frame().prefs.set("os.asked", frame::Json(!first));
    if (first) {
      put(state / "disk/data/settings.env", "KEYBOARD=us\nKEYBOARD_VARIANT=\nTIMEZONE=Europe/Brussels\n");
      put(base / "efi/prev-lang:kbd-7c436110-ab2a-4bbb-a880-fe41995c9f82", std::string("\7\0\0\0fr-CH:18\0", 13));
      put(base / "gear/input", "N: Name=\"Power Button\"\nH: Handlers=kbd event0 \nB: EV=3\n\n"
                               "N: Name=\"Apple SPI Keyboard\"\nH: Handlers=sysrq kbd event5 leds \nB: PROP=0\nB: EV=120013\n\n"
                               "N: Name=\"Apple SPI Touchpad\"\nH: Handlers=mouse0 event6 \nB: PROP=5\nB: EV=b\n\n"
                               "N: Name=\"Logitech G502\"\nH: Handlers=mouse1 event7 \nB: PROP=0\nB: EV=17\n\n"
                               "N: Name=\"Logitech G502\"\nH: Handlers=sysrq kbd event8 \nB: PROP=0\nB: EV=100013\n");
      fs::create_directories(base / "gear/asound/card0/pcm0p"); fs::create_directories(base / "gear/asound/card1/pcm0p"); fs::create_directories(base / "gear/asound/card2/midi0");
      put(base / "gear/asound/cards", " 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n                      HDA Intel PCH at 0x92f40000 irq 140\n 1 [USB            ]: USB-Audio - Scarlett 2i2 USB\n                      Focusrite Scarlett 2i2 USB at usb\n 2 [Push           ]: USB-Audio - Ableton Push\n");
      setenv("FORTUAN_OS_EFI", (base / "efi").c_str(), 1);
      setenv("FORTUAN_OS_GEAR", (base / "gear").c_str(), 1);
    }
    app->showArrangement(true);
    sys = std::make_unique<os::System>(*app);
    settle(.3);
  }
  ~Rig() {
    sys.reset();
    app->frame().shutdown();
    std::error_code e;
    fs::remove_all(base / "efi", e);  // a ':' in a file's name: the folder could not be kept with the build
  }
  void battery(int percent, const std::string& status) {
    for (auto& [k, v] : std::vector<std::pair<std::string, std::string>>{{"type", "Battery"}, {"capacity", std::to_string(percent)}, {"status", status}, {"charge_now", "3200000"}, {"charge_full", "5000000"}, {"current_now", "1600000"}}) put(base / "power/BAT0" / k, v + "\n");
  }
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
  void png(const std::string& n, double rest = .3) { settle(rest); SkPixmap pm; SkFILEWStream f((out + "/" + n + ".png").c_str()); if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {}); }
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
  check(fs::equivalent(r.home / ".vst3", r.home / "Plug-ins") && fs::equivalent(r.home / ".clap", r.home / "Plug-ins") && fs::equivalent(r.home / ".lv2", r.home / "Plug-ins"), "plug-ins are looked for in Plug-ins");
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
  // ---- taken along from another computer: a stick with a folder "For Fortuan OS"
  {
    const fs::path b = r.media / "FORTUANSWAP/For Fortuan OS";
    put(b / "Plug-ins/Gain.vst3/Contents/x86_64-linux/Gain.so", "x");
    put(b / "Songs/Loop idea.421", "song");
    put(b / "free.json", "[{\"id\":\"a\",\"name\":\"Surge XT\"}]");
    auto again = [&] { fs::remove(r.state / "drives/nvme0n1p5.json"); r.until([&] { return !r.sys->drives.of((r.media / "FORTUANSWAP").string()); }, 3); r.drive("nvme0n1p5", "FORTUANSWAP", true, true); };
    again();
    check(r.says("From your other computer: 1 plug-in, 1 song"), "a card says what was taken along");
    check(!r.find("Linux version", true), "free ones are not offered: that is off");
    r.png("8b-bag");
    r.press("Bring in");
    check(r.until([&] { return fs::exists(r.home / "Songs/Loop idea.421") && fs::exists(r.home / "Plug-ins/Gain.vst3"); }), "Bring in copies both");
    again();
    r.settle(.6);
    check(!r.find("From your other computer", true), "the same things are not asked about twice");
    r.press("Offer free ones from my Mac");
    check(r.says("Surge XT has a free Linux version. Get it?"), "switched on, it asks");
    r.png("8c-free");
    r.press("Get");
    check(r.says("Surge XT is here now"), "and gets it after a yes");
    fs::remove(r.state / "drives/nvme0n1p5.json");
    r.until([&] { return !r.sys->drives.of((r.media / "FORTUANSWAP").string()); }, 3);
  }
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

// The outputs mixer: volumes, curves, places, dim, and what is heard on the way to an output (tools/own-system/programs/out-ring.h)
void outputs(const std::string& out, const std::string& theme) {
  Rig r(out, theme);
  os::Outputs& O = r.sys->outputs();
  auto heard = [&](const std::string& t) { return r.until([&] { return got(r.base / "told").find(t + "\n") != std::string::npos; }, 4); };
  const auto eq = [&](const std::string& id) { return got(r.state / "disk/data/eq" / id); };
  check(r.until([&] { return O.list().size() == 2; }) && O.list()[0].name == "Speakers" && O.list()[1].name == "ZOOM AMS-24", "both sound cards, the computer's own first");
  check(eq("PCH").find("split 2500\nend\n") != std::string::npos && eq("PCH").find("band") == std::string::npos, "speakers start flat, and their split stays");
  // ---- the filters: as fortuan-eq.h works them out
  const auto near_ = [](double a, double b) { return std::fabs(a - b) < .05; };
  check(near_(os::eqDb({'b', 1000, 6, 1}, 1000), 6) && near_(os::eqDb({'l', 200, -4, .7}, 20), -4) && near_(os::eqDb({'h', 4000, 3, .7}, 20000), 3) && near_(os::eqDb({'b', 1000, -12, 14}, 2000), 0), "a bell, both shelves, a notch filter");
  // ---- the window
  const auto top = [&](const char* t) { const SkRect b = r.in(r.app->arrangement()->topBar(), t, false)->winRect(); r.click({b.centerX(), b.centerY()}); };
  check(r.in(r.app->arrangement()->topBar(), "Outputs", false) && !r.in(r.app->arrangement()->topBar(), "DIM", true), "its button at the top of Fortuan, and no DIM there");
  r.png("os-top");
  top("Outputs");
  check(r.find("outputs window") && r.find("output Speakers") && r.find("output ZOOM AMS-24"), "the button opens it: one strip an output");
  r.png("os-outputs");
  {  // the fader
    const SkRect b = r.find("output Speakers")->winRect();
    const SkPoint a{b.left() + 37, b.top() + 200};
    r.ev(PointerEvent::Move, a); r.ev(PointerEvent::Down, a);
    check(O.of("PCH")->db == -9, "a press beside the fader does not jump");
    r.ev(PointerEvent::Move, {a.x(), a.y() + 60});
    r.ev(PointerEvent::Up, {a.x(), a.y() + 60});
    const double db = O.of("PCH")->db;
    char t[48];
    std::snprintf(t, sizeof t, "sound level PCH %.2f", db);
    check(db < -11 && db > -30 && heard(t), "a drag turns it down, and the system is told where it ended");
  }
  r.press("Mute");
  check(heard("sound level AMS24 -51.00") && O.muted("AMS24"), "Mute under the last strip");
  r.press("Mute");
  check(heard("sound level AMS24 -3.00") && !O.muted("AMS24"), "and as loud as before");
  // ---- a point
  auto* G = r.find("equalizer curve");
  check(G != nullptr, "the curve");
  if (!G) return;
  r.click({r.find("output Speakers")->winRect().centerX(), r.find("output Speakers")->winRect().top() + 40});
  const SkRect g = G->winRect();
  const auto at = [&](double hz, double db) { return SkPoint{g.left() + g.width() * (float)(std::log10(hz / 20) / 3), g.centerY() - (float)(db / 18) * g.height() / 2}; };
  const auto drag = [&](SkPoint a, SkPoint b) { r.ev(PointerEvent::Move, a); r.ev(PointerEvent::Down, a); for (int i = 1; i <= 6; ++i) r.ev(PointerEvent::Move, {a.x() + (b.x() - a.x()) * i / 6, a.y() + (b.y() - a.y()) * i / 6}); r.ev(PointerEvent::Up, b); };
  drag(at(420, 0), at(250, -5));
  check(std::fabs(O.curve("PCH").points[1].f - 250) < 6 && std::fabs(O.curve("PCH").points[1].g + 5) < .3 && eq("PCH").find("band b 2") != std::string::npos && eq("PCH").find("split 2500") != std::string::npos, "a dragged point is in the settings the sound reads");
  check(O.curve("AMS24").points[1].g == 0, "the other output keeps its own");
  r.click(at(1200, 6), 0, 2);
  check(O.curve("PCH").points.size() == 5 && std::fabs(O.curve("PCH").points[4].g - 6) < .3, "a double click adds one");
  r.png("os-curve");
  r.press("Remove point");
  check(O.curve("PCH").points.size() == 4, "and it goes again");
  r.press("Equalizer");
  check(!O.curve("PCH").on && eq("PCH").find("band") == std::string::npos, "Equalizer off: nothing of it is left");
  r.press("Equalizer");
  check(O.curve("PCH").on && eq("PCH").find("band") != std::string::npos, "and on again");
  // ---- places
  O.addPlace("Club");
  r.settle();
  O.setCurve("PCH", os::Curve::flat());
  check(eq("PCH").find("# place Club\n") == 0 && eq("PCH").find("band") == std::string::npos, "a place has curves of its own");
  r.press("Home");
  check(r.until([&] { return O.place() == 0 && eq("PCH").find("band b 2") != std::string::npos; }, 2), "Home brings its curves back");
  // ---- dim, at once with the press, and off with a whole click
  {
    const SkRect d = r.find("DIM")->winRect();
    r.ev(PointerEvent::Move, {d.centerX(), d.centerY()});
    r.ev(PointerEvent::Down, {d.centerX(), d.centerY()});
    check(O.dim() && got(r.base / "fortuan.monitor") == "dim -20\nend\n", "DIM works in the moment it is pressed");
    r.ev(PointerEvent::Up, {d.centerX(), d.centerY()});
    check(O.dim(), "and letting go does not end it");
    r.press("Mono");
    check(got(r.base / "fortuan.monitor") == "dim -20\nmono\nend\n", "mono beside it");
    r.png("os-dim");
    r.press("DIM");
    r.press("Mono");
    check(!O.dim() && !O.mono() && !fs::exists(r.base / "fortuan.monitor"), "both off: nothing of it is left");
    r.app->frame().cmds.run("os.dim");
    auto* b = static_cast<ui::Button*>(r.in(r.app->arrangement()->topBar(), "Outputs", false));
    check(O.dim() && b && b->on() && b->tip.find("DIM is on") != std::string::npos, "a command, so that a key can have it; Outputs at the top turns red");
    r.png("os-dim-top");
    r.app->frame().cmds.run("os.dim");
    check(!O.dim() && !b->on(), "and off");
  }
  const std::string loud = got(r.base / "sound");
  put(r.base / "sound", std::string(loud).replace(loud.find("false"), 5, "true"));
  r.press("Mute all outputs");
  check(heard("sound quiet") && r.until([&] { return O.quiet(); }, 3), "Mute: the system silences every output");
  put(r.base / "sound", loud);
  O.ask();
  check(r.until([&] { return !O.quiet(); }, 3), "what the system says wins");
  // ---- what is heard on the way: a song, then feedback in it
  const std::string ring = (r.base / "fortuan.out-PCH").string();
  check(fs::file_size(ring) == sizeof(out_ring), "the ring in memory is there while the window is open");
  auto* m = static_cast<out_ring*>([&] { const int f = open(ring.c_str(), O_RDWR); void* p = mmap(nullptr, sizeof(out_ring), PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); close(f); return p; }());
  m->rate = 48000;
  uint64_t n = 0;
  unsigned seed = 1;
  double soft = 0;
  const auto play = [&](double sec, double hz, double loud, bool note = false) {  // in step with the pictures: 800 frames each
    for (double t = 0; t < sec; t += 1 / 60.0) {
      for (int i = 0; i < 800; ++i, ++n) {
        seed = seed * 1664525u + 1013904223u;
        soft += (((seed >> 8) / 8388608.0 - 1) - soft) * .1;
        double v = soft * .15;
        if (hz > 0) v += loud * std::sin(2 * M_PI * hz * (double)n / 48000);
        if (note) v += loud * .4 * std::sin(4 * M_PI * hz * (double)n / 48000);
        m->s[n % OUT_FRAMES][0] = m->s[n % OUT_FRAMES][1] = (int32_t)(v * 2147483647);
      }
      __atomic_store_n(&m->at, n, __ATOMIC_RELEASE);
      r.frame();
    }
  };
  if (r.app->sound()) r.app->sound()->inputInUse = [] { return true; };
  play(1.5, 0, 0);
  check(!r.app->sound() || !os::ringing(), "noise is no feedback");
  play(1.5, 440, .2, true);
  check(!os::ringing(), "a held note with an overtone is none");
  play(.6, 2400, .3);
  check(!os::ringing(), "nor is a moment of one tone");
  play(1.2, 2400, .3);
  check(std::fabs(os::ringing() - 2400) < 8, "one tone that stays is");
  r.png("os-feedback", 0);
  {
    const float px = at(2400, 0).x();
    r.click({px, g.top() + 62});
  }
  check(O.curve("PCH").notches.size() == 1 && std::fabs(O.curve("PCH").notches[0].f - 2400) < 8 && eq("PCH").find(" -12.00 14.000\n") != std::string::npos, "one press: a notch filter there");
  play(.5, 0, 0);
  // ---- Live: locked, the lock opens it
  r.app->newSong("");
  r.settle();
  r.app->arrangement()->livePlay().setOn(true, 0);
  play(.5, 0, 0);
  const auto before = O.curve("PCH").points[1].f;
  drag(at(before, O.curve("PCH").points[1].g), at(800, 6));
  check(O.locked() && O.curve("PCH").points[1].f == before, "Live: the curve is locked");
  r.png("os-live");
  r.click({g.right() - 21, g.top() + 21});
  check(!O.locked(), "a click on the lock opens it");
  drag(at(before, O.curve("PCH").points[1].g), at(800, 6));
  check(std::fabs(O.curve("PCH").points[1].f - 800) < 12, "and the point moves");
  r.app->arrangement()->livePlay().setOn(false, 0);
  munmap(m, sizeof *m);
  // ---- the web's own fader: there while it runs, beside the outputs
  const auto state = [&](const std::string& t) { put(r.base / "fortuan-web/new", t + "\n"); fs::rename(r.base / "fortuan-web/new", r.base / "fortuan-web/state"); };
  check(!r.find("source Web"), "no web, no fader for it");
  state("open");
  check(r.until([&] { r.settle(.3); return r.find("source Web") != nullptr; }), "it runs: a fader");
  O.setVolume(os::Outputs::kWeb, -12);
  check(std::fabs(r.app->frame().prefs.number("web.volume") - .501) < .002 && std::fabs(al::WebIn::get().gain - .2512f) < .001f && got(r.base / "told").find("@web") == std::string::npos, "it is the volume at the top, and no card's");
  r.app->arrangement()->onWebVolume(.8f);
  r.settle(.4);
  check(std::fabs(O.of(os::Outputs::kWeb)->db + 3.876) < .01, "and the other way round");
  O.setMuted(os::Outputs::kWeb, true);
  check(al::WebIn::get().gain == 0.f && O.muted(os::Outputs::kWeb), "mute");
  O.setMuted(os::Outputs::kWeb, false);
  check(std::fabs(al::WebIn::get().gain - .64f) < .001f, "and back");
  al::WebIn::get().peakL = .3f; al::WebIn::get().peakR = .25f;
  r.png("os-web");
  state("none");
  check(r.until([&] { r.settle(.3); return !r.find("source Web"); }), "it ends: gone");
  // ---- help, and everything kept
  r.press("Help for outputs");
  check(r.find("help for outputs") && !r.find("equalizer curve") && r.find("DIM"), "the question mark explains, and DIM stays in sight");
  r.png("os-help");
  r.app->frame().cmds.run("os.outputs");
  r.settle();
  check(!r.find("outputs window") && !fs::exists(ring), "closed: the ring is gone");
  const std::string kept = got(r.base / "settings/outputs.json");
  check(kept.find("Club") != std::string::npos && kept.find("notches") != std::string::npos, "places and curves are kept");
  os::Outputs again(*r.sys);
  check(again.places().size() == 2 && again.place() == 0 && again.curve("PCH").notches.size() == 1, "and there after a start");
}

// Settings > System: what X is told (input_shared.h), what the system's tool hears, the acceleration's picture
void input(const std::string& out, const std::string& theme) {
  Rig r(out, theme);
  frame::Prefs& P = r.app->frame().prefs;
  auto told = [&] { FnInput n; const std::string s = got(r.state / "input"); if (s.size() != sizeof n) return FnInput{}; std::memcpy(&n, s.data(), sizeof n); return n; };
  auto heard = [&](const std::string& t) { return r.until([&] { return got(r.base / "told").find(t + "\n") != std::string::npos; }, 4); };
  FnInput n = told();
  check(n.magic == FN_INPUT_MAGIC && n.to[FN_PAD].speed == 1 && n.to[FN_PAD].track == 0.6875f && n.scrollTrack == 0.3125f && n.to[FN_PAD].accel == FN_ACCEL_MAC && n.to[FN_PAD].natural == 1 && !n.fix && !n.grab, "X hears the usual settings");
  check(P.text("sys.layout") == "ch:fr_mac" && P.text("sys.zone") == "Europe/Zurich" && P.isDefault("sys.layout"), "Settings start from what the computer uses");
  P.set("sys.padSpeed", frame::Json(25.0));
  check(std::fabs(told().to[FN_PAD].track - 0.34375) < 1e-6 && told().to[FN_MOUSE].track == 0 && told().to[FN_MOUSE].speed == 1 && told().turn != n.turn, "a slider reaches X at once, the trackpad's alone");
  check(heard("keep"), "and is kept a moment later");
  P.set("sys.grab", frame::Json(true));
  check(told().grab == 1 && heard("put TOUCH_GRAB on"), "three fingers grab, and the desktops hear of it");
  P.set("sys.taps", frame::Json(false)); check(heard("put TRACKPAD_TAPS off"), "the trackpad's taps");
  P.set("sys.press", frame::Json("soft")); P.set("sys.feel", frame::Json("hard")); check(heard("put TRACKPAD_PRESS soft") && heard("put TRACKPAD_FEEL hard"), "how hard a click is, and how it feels");
  P.set("sys.fans", frame::Json("quiet")); check(heard("put FANS quiet"), "fans");
  P.set("sys.zone", frame::Json("Europe/Brussels")); check(heard("put TIMEZONE Europe/Brussels"), "time zone");
  P.set("sys.repeatRate", frame::Json(40.0)); check(heard("put KEY_REPEAT 400,40"), "key repeat");
  P.set("sys.mouseAccel", frame::Json(false)); check(told().to[FN_MOUSE].accel == FN_ACCEL_OFF && told().to[FN_PAD].accel == FN_ACCEL_MAC, "acceleration off for the mouse alone");
  r.app->newSong("");
  r.settle();
  song::Song* S = r.app->arrangement()->song();
  S->addSection("Intro", 0, 16);
  S->addSection("Drop", 16, 16);
  // Live has its own kind; a text field makes the trackpad rest
  r.app->arrangement()->livePlay().setOn(true, 0);
  r.sys->look();
  check(heard("radio bt stage"), "Live: an unused Bluetooth is off");
  check(r.sys->onStage() && told().to[FN_PAD].accel == FN_ACCEL_TWO, "Live: two speeds");
  r.app->arrangement()->livePlay().setOn(false, 0);
  r.sys->look();
  check(told().to[FN_PAD].accel == FN_ACCEL_MAC, "and back");
  // the double letters
  P.set("sys.fix", frame::Json(true));
  P.set("sys.fixMs", frame::Json(60.0));
  check(told().fix == 1 && told().fixMs == 60 && r.sys->input().doubledText() == "E 14, T 3", "double letters: on, and the worst keys first");
  r.app->frame().cmds.run("sys.forget");
  check(r.sys->input().doubledText() == "None", "counted from zero again");
  // the page
  size_t tab = 0;
  for (size_t i = 0; i < frame::settingsSchema().size(); ++i) if (frame::settingsSchema()[i].id == "system") tab = i;
  for (int page : {0, 1, 2, 4}) {
    P.run["settings.page." + std::to_string(tab)] = page;
    ui::View* w = frame::openSettings(r.app->ui(), P, {}, "system");
    r.settle();
    r.png("in-" + std::to_string(page + 1));
    if (!page) {
      P.set("sys.accelKind", frame::Json("own"));
      r.settle();
      ui::View* v = r.find("Acceleration");
      for (ui::View* q : r.app->ui().layers()) if (ui::View* l = r.last(q, "Acceleration")) v = l;
      check(v != nullptr, "the picture of the acceleration");
      if (v) {
        ScrollEvent down;
        down.x = Rig::W / 2.f;
        down.y = Rig::H / 2.f;
        down.dy = -3000;
        down.precise = true;
        r.app->scroll(down);
        r.settle();
        const SkRect a = v->winRect();
        const float y0 = a.bottom() - 26, k = (a.height() - 52) / 3.2f;
        const SkPoint dot{a.left() + 12 + (a.width() - 24) * 0.75f / 2.6f, y0 - 0.7f * k};
        r.ev(PointerEvent::Move, dot); r.ev(PointerEvent::Down, dot); r.ev(PointerEvent::Move, {dot.x(), y0 - 2 * k}); r.ev(PointerEvent::Up, {dot.x(), y0 - 2 * k});
        check(std::fabs(told().own[1] - 2) < 0.06 && told().to[FN_PAD].accel == FN_ACCEL_OWN, "a dot dragged up: the pointer goes twice as far there");
        r.png("in-own");
      }
      P.reset("sys.accelKind");
    }
    r.app->ui().closeLayer(w);
    r.settle();
  }
  // Wi-Fi, Bluetooth and the lock
  P.run["settings.page." + std::to_string(tab)] = 3;
  ui::View* w = frame::openSettings(r.app->ui(), P, {}, "system");
  check(r.until([&] { return r.find("Magic Keyboard") != nullptr; }, 4), "the page shows what is near");
  r.png("in-wireless");
  os::Radio& radio = r.sys->radio();
  radio.join("Stage", "night train");
  check(got(r.base / "fortuan.pass") == "night train" && heard("radio wifi join Stage") && got(r.base / "told").find("night train") == std::string::npos, "a password goes through a file, never through a command");
  put(r.base / "radio.bt.pair", R"({"wifi":{"there":true,"on":false,"list":[]},"bt":{"there":true,"on":true,"list":[]},"err":"","code":"481516"})");
  radio.ask({"bt", "pair", "AA:00:00:00:00:01"});
  check(r.until([&] { return got(r.base / "told").find("radio bt wait") != std::string::npos; }, 4) && r.until([&] { return !radio.busy(); }, 4) && radio.code().empty(), "a code is shown until the keyboard has answered");
  put(r.base / "radio.wifi.join", R"({"wifi":{"there":true,"on":true,"list":[]},"bt":{"there":true,"on":false,"list":[]},"err":"Wrong password"})");
  radio.join("Stage", "wrong");
  check(r.until([&] { return radio.says() == "Wrong password"; }, 4), "what went wrong is said");
  r.app->ui().closeLayer(w);
  r.settle();
  check(radio.onChange.empty(), "a closed page asks nothing");
  r.app->frame().cmds.run("sys.lock");
  check(heard("lock set words") && r.until([&] { return radio.locks(); }, 4), "lock without a password: one is chosen first");
  r.app->frame().cmds.run("sys.lock");
  check(heard("lock "), "and then it locks");
  r.app->frame().cmds.run("sys.lockForget");
  check(r.until([&] { return !radio.locks(); }, 4), "and it can be taken away");
  // battery, clock, the set's time
  os::Battery b = os::readBattery();
  check(b.there && b.percent == 64 && !b.plugged && b.minutes == 120 && os::inHours(130) == "2 h 10 min", "battery: 64 %, two hours left");
  r.battery(80, "Charging"); b = os::readBattery();
  check(b.charging && b.plugged && b.minutes == 68, "and how long until it is full");
  r.battery(57, "Full"); check(os::readBattery().percent == 100, "a worn battery that is full says 100");
  r.battery(80, "Charging");
  check(os::guessFrom("en-GB:252").zone.empty(), "British English alone says nothing of the country");
  check(os::setText(12, 0) == "12 min" && os::setText(12, 45) == "12 / 45 min" && os::setText(48, 45) == "45 min, 3 over", "the set's time in words");
  P.set("sys.setMinutes", frame::Json(45));
  r.settle();
  auto top = [&](const char* t) { return r.in(r.app->arrangement()->topBar(), t, false); };
  check(top("80 %") && !top("0 / 45 min"), "the top bar shows the battery; no set's time while Live is off");
  r.png("in-top");
  r.app->arrangement()->livePlay().setOn(true, 0); r.sys->look(); r.settle();
  check(top("0 / 45 min") != nullptr, "Live: how long you have been playing");
  r.png("in-top-live");
  // a second screen
  auto plug = [&](const std::string& t) { put(r.state / "screens/new", t); fs::rename(r.state / "screens/new", r.state / "screens/list"); };
  auto asks = [&] { return r.find("Stage page") != nullptr; };
  plug("DP-1\n");
  check(r.until([&] { return r.sys->screens().there().size() == 1; }, 4) && !asks(), "a second screen in Live: nothing is asked");
  r.app->arrangement()->livePlay().setOn(false, 0); r.sys->look(); r.settle();
  check(asks(), "but after it");
  r.png("in-screen");
  r.sys->screens().use("stage");
  check(heard("screens stage"), "the page for the stage");
  r.sys->look();
  check(got(r.base / "fortuan.stage").find("\nset 45\n") != std::string::npos && got(r.base / "fortuan.stage").rfind("song ", 0) == 0, "which hears what it needs");
  plug("");
  check(heard("screens off") && !asks(), "pulled out: off, and the question goes");
  // the pointer: its size is told to the system; shaking makes it big for a moment
  P.set("sys.pointer", frame::Json("200"));
  check(heard("put POINTER 200"), "the pointer's size");
  platform::Shake sh;
  double w0 = 10;
  float px = 100;
  bool big = false;
  for (int turn = 0; turn < 8; ++turn) for (int i = 0; i < 8; ++i) big = sh.moved(px += turn % 2 ? -20 : 20, 50, w0 += 0.01);
  check(big && sh.left(w0) > 0.3 && !sh.big(w0 + 0.7), "shaking: big for a moment");
  sh = {}; big = false;
  for (int turn = 0; turn < 6; ++turn) for (int i = 0; i < 40; ++i) big |= sh.moved(px += turn % 2 ? -9 : 9, 50, w0 += 0.01);
  for (int turn = 0; turn < 4; ++turn) for (int i = 0; i < 8; ++i) big |= sh.moved(px += turn % 2 ? -30 : 30, 50, w0 += 0.01);  // a quick mouse, two times there and back
  for (int turn = 0; turn < 12; ++turn) for (int i = 0; i < 6; ++i) big |= sh.moved(px += turn % 2 ? -15 : 15, 50, w0 += 0.01);
  for (int i = 0; i < 200; ++i) big |= sh.moved(px += 14, 50, w0 += 0.01);
  for (int turn = 0; turn < 12; ++turn) for (int i = 0; i < 6; ++i) big |= sh.moved(px += turn % 2 ? -4 : 4, 50, w0 += 0.01);
  check(!big, "going to and fro, across, or trembling is no shaking");
  // Control twice, and when it goes out of sight
  platform::ControlTwice two;
  auto tap = [&](double t, bool alone = true) { const bool a = two.key(true, true, alone, t); two.key(true, false, alone, t + 0.05); return a; };
  check(!tap(1) && tap(1.2) && !tap(1.4), "Control twice");
  check(!tap(5) && !tap(6), "not slowly");
  check(!tap(8) && !two.key(false, true, true, 8.1) && !tap(8.2), "not with another key between");
  two = {};
  two.key(true, true, true, 10); two.key(true, false, true, 11);
  check(!tap(11.1), "not after it was held");
  platform::PointerRest rest;
  rest.moved(10);
  check(!rest.hidden(20, true, true, false) && !rest.hidden(12, true, true, true) && rest.hidden(13, true, true, true) && !rest.hidden(13, true, false, true) && std::fabs(rest.left(12, true, true) - 1) < 1e-9,
        "in Live the pointer goes after three seconds");
  rest.typed();
  check(rest.hidden(10.1, true, true, false) && !rest.hidden(10.1, false, false, false), "and while you type");
  rest.moved(10.2);
  check(!rest.hidden(10.3, true, true, false), "moving brings it back");
  // the pointer of other programs
  check(pointerLook().look == 7, "the cross from the start (Ilja, 28 Dec 2026)");
  const fs::path icons = r.base / "icons/Fortuan";
  PointerLook look;
  look.look = 5;
  check(os::writePointerTheme(look, icons.string()), "a theme for other programs");
  const std::string x = got(icons / "cursors/left_ptr");
  auto word = [&](size_t at) { uint32_t v = 0; for (int i = 0; i < 4 && at + i < x.size(); ++i) v |= (uint32_t)(uint8_t)x[at + i] << (8 * i); return v; };
  const uint32_t first = word(24), w0px = word(first + 16);
  check(x.rfind("Xcur", 0) == 0 && word(4) == 16 && word(first) == 36 && word(first + 4) == 0xfffd0002 && word(first + 8) == 24 && word(first + 20) == w0px && word(36) == first + 36 + w0px * w0px * 4,
        "in X's own form, one picture after another");
  check(fs::exists(icons / "cursors/pointer") && fs::exists(icons / "cursors/ew-resize") && got(icons / "index.theme").find("Inherits=Adwaita") != std::string::npos, "every shape by its names, the others from Adwaita");
  look.look = 0;
  check(os::writePointerTheme(look, icons.string()) && !fs::exists(icons), "System: it is taken away");
  P.set("sys.look", frame::Json("5"));
  check(pointerLook().look == 5 && heard("pointer") && r.until([&] { return fs::exists(r.home / ".icons/Fortuan/cursors/left_ptr"); }, 4), "another look: other programs hear of it");
  P.reset("sys.look");
  // a held letter
  ui::TextField* field = nullptr;
  { auto box = std::make_unique<ui::Box>(ui::Box::Panel, 8, true); box->padding(12); field = box->add<ui::TextField>("caf", "name", 200); r.app->ui().openLayer(std::move(box), {300, 300}, false, false); }
  r.settle();
  os::Accents& ac = r.sys->accents();
  auto down = [&](Key k, const char* t, bool again, uint8_t pos = 0) { KeyEvent e{true, again, k, 0, pos}; if (!ac.key(e)) r.app->key(e); if (*t && !ac.text(t)) r.app->text({t, false}); r.settle(.05); };
  down(Key::E, "e", false); down(Key::E, "e", true);
  check(!ac.open(), "nothing is typed anywhere: a held key is a key");
  r.app->ui().focus(field);
  KeyEvent end; end.key = Key::End; field->key(end);
  down(Key::E, "e", false); down(Key::E, "e", true); down(Key::E, "e", true);
  check(ac.open() && field->value() == "cafe" && r.app->ui().focused() == field, "a held e: its relatives, and no more e");
  r.png("in-accents");
  down(Key::Unknown, "&", false, 2);  // the 1 of a Belgian keyboard
  check(!ac.open() && field->value() == "caf\xC3\xA9", "the first one, with the key under the 1");
  down(Key::X, "x", false); down(Key::X, "x", true);
  check(!ac.open() && field->value() == "caf\xC3\xA9xx", "a letter without relatives repeats");
  down(Key::A, "a", false); down(Key::A, "a", true); down(Key::Right, "", false); down(Key::Right, "", false); down(Key::Enter, "", false);
  check(field->value() == "caf\xC3\xA9xx\xC3\xA2", "with the arrows and Enter");
  down(Key::O, "o", false); down(Key::O, "o", true); down(Key::Escape, "", false);
  check(!ac.open() && r.app->ui().focused() == field, "Escape: only the row goes");
  down(Key::O, "o", true); 
  if (ui::View* v = r.find("Relatives of a letter")) { const SkRect k = v->children()[1]->winRect(); r.click({k.centerX(), k.centerY()}); }
  check(field->value() == "caf\xC3\xA9xx\xC3\xA2\xC3\xB6", "with the pointer");
  r.app->ui().focus(nullptr);
  // the glide after a flick
  platform::Glide g;
  double t = 1, way = 0;
  for (int i = 0; i < 10; ++i) g.moved(0, 16, t += 0.008);  // 2000 points a second
  check(!g.step(t + 0.02, 0.016) && !g.gliding(), "fingers still on: nothing glides");
  int steps = 0;
  bool ended = false;
  for (t += 0.045; !ended && steps < 1000; t += 0.016) { const auto s = g.step(t, 0.016); if (!s) break; way += s->dy; ended = s->ends; ++steps; }
  check(ended && way > 600 && way < 1200 && g.next(t, 0.016) < 0, "a flick glides on and ends (" + std::to_string((int)way) + " points, " + std::to_string(steps) + " steps)");
  for (int i = 0; i < 10; ++i) g.moved(0, 0.5, t += 0.01);
  check(!g.step(t + 0.045, 0.016) && g.next(t + 0.05, 0.016) < 0, "slow scrolling stays where it is");
  // with fortuan-input.so: it says when they are lifted, how fast they were, and when they are back
  platform::Glide::Fingers f{true, 7, 3, 0, 3000};
  auto pull = [&] { for (int i = 0; i < 10; ++i) g.moved(0, 16, t += 0.008); };
  auto flick = [&](double frame) {  // how far, and the places in between
    std::vector<double> v;
    g.idle(f); pull(); ++f.lifted; t += 0.005;
    for (bool end = false; !end && v.size() < 2000; t += frame) { const auto s = g.step(t, frame, f); if (!s) break; v.push_back(s->dy); end = s->ends; }
    return v;
  };
  auto sum = [](const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s; };
  g.idle(f); pull();
  check(!g.step(t + 0.1, 0.016, f) && !g.step(t + 0.2, 0.016, f) && g.next(t + 0.2, 0.016) < 0, "fingers that rest after a pull: nothing glides");
  const auto a = flick(1 / 60.), quick = flick(1 / 144.);
  bool even = true;
  for (size_t i = 2; i + 2 < quick.size(); ++i) even &= quick[i] <= quick[i - 1] + 1e-6 && quick[i] >= 0;
  check(sum(a) > 600 && sum(a) < 1200 && std::fabs(sum(a) - sum(quick)) < 2 && even, "a flick goes as far on every screen, and only ever slower (" + std::to_string(sum(a)) + ", " + std::to_string(sum(quick)) + " points, " + std::to_string(a.size() / 60.) + " s)");
  g.idle(f); pull(); ++f.lifted;
  check(g.step(t += 0.005, 0.016, f) && g.gliding(), "it glides the moment they are lifted");
  ++f.touched;
  const auto s = g.step(t += 0.004, 0.016, f);
  check(s && s->ends && s->dy == 0 && !g.gliding(), "a touch holds it");
}
// the first start: found, chosen, asked; and starting fresh
void firstStart(const std::string& out, const std::string& theme) {
  auto g = [](const char* s) { const os::Guess v = os::guessFrom(s); return v.layout + " " + v.zone; };
  check(g("fr-BE:6") == "be Europe/Brussels" && g("de:3") == "de:mac Europe/Berlin" && g("en-GB:2") == "gb:mac Europe/London", "the Mac's own keyboard number says letters and place");
  check(g("en-DE:3") == "de:mac Europe/Berlin" && g("en-US:0") == "us " && g("fr-CA:80") == "ca " && g("nl-BE:1") == "fr:mac Europe/Brussels", "a country with several times is not guessed");
  check(g("") == " " && g("fr") == " " && g("fr:") == " " && g("xx:99999") == " ", "nothing known: nothing guessed");
  Rig r(out, theme, true);
  auto& P = r.app->frame().prefs;
  auto told = [&] { return got(r.base / "told"); };
  r.app->newSong("");
  r.settle();
  r.app->arrangement()->song()->addSection("Intro", 0, 16);
  r.app->arrangement()->livePlay().setOn(true, 0); r.sys->look(); r.settle();
  check(!r.find("Set up this computer", true), "never in Live");
  r.app->arrangement()->livePlay().setOn(false, 0); r.sys->look(); r.settle();
  check(r.find("Set up this computer", true) && P.text("sys.layout") == "ch:fr_mac" && P.text("sys.zone") == "Europe/Zurich", "the first start asks, with the right ones chosen");
  check(r.until([&] { return told().find("put KEYBOARD ch:fr_mac") != std::string::npos && told().find("put TIMEZONE Europe/Zurich") != std::string::npos; }, 4), "and they are in use already");
  r.png("first-start-1");
  P.set("sys.layout", frame::Json("be"));
  r.settle();
  check(r.find("Belgian") != nullptr && r.find("English") && r.find("1 of 4"), "another keyboard shows at once");
  r.press("Continue");
  r.settle();
  check(r.until([&] { return r.find("Stage") != nullptr; }) && r.find("Wi-Fi") && r.find("Bluetooth"), "the networks around, to choose from");
  r.png("first-start-2");
  r.press("Continue");
  r.settle();
  check(r.find("Trackpad") && r.find("Mouse") && r.find("Two-finger scroll"), "a speed for each that is there");
  const bool tap = P.flag("sys.tap");
  r.press("Tap to click");
  check(P.flag("sys.tap") != tap, "and what the trackpad does");
  r.png("first-start-3");
  r.press("Continue");
  r.settle();
  check(r.find("4 of 4") && !r.find("Continue"), "four pages, no more");
  check(r.find("Apple SPI Keyboard") && r.find("Apple SPI Touchpad") && r.find("Logitech G502") && r.find("Scarlett 2i2 USB") && r.find("Controller") && r.find("Ableton Push") && !r.find("Power Button"), "it lists what is plugged in");
  r.png("first-start-4");
  r.press("Back");
  r.settle();
  check(r.find("3 of 4") != nullptr, "back is possible");
  r.press("Continue");
  r.settle();
  r.press("Start");
  r.sys->look(); r.settle();
  check(!r.find("Set up this computer", true) && P.flag("os.asked"), "asked once");
  r.app->frame().cmds.run("sys.fresh");
  r.settle();
  r.png("first-fresh");
  r.press("Cancel");
  check(told().find("fresh") == std::string::npos && P.text("sys.layout") == "be", "Cancel: nothing happens");
  setenv("PATH", (r.tools.string() + ":" + std::getenv("PATH")).c_str(), 1);
  r.tool("systemctl", "echo \"systemctl $@\" >> " + (r.base / "told").string());  // stands in for the real one
  r.app->frame().cmds.run("sys.fresh");
  r.settle();
  r.press("Start fresh");
  check(r.until([&] { return told().find("systemctl reboot") != std::string::npos; }, 4) && told().find("fresh\n") < told().find("systemctl reboot"), "start fresh: told, then it restarts");
  check(!P.flag("os.asked") && P.text("sys.layout") == "us" && fs::exists(r.home / "Songs"), "settings as they came, it asks again, songs are there");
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
  check(fs::is_fifo(r.base / "fortuan-web/sound"), "the pipe for the web's sound is there before the web is");
  r.png("web-1-off");
  // the first time Firefox has to be fetched (web-get writes how far it is)
  auto state = [&](const std::string& t) { put(r.base / "fortuan-web/new", t + "\n"); fs::rename(r.base / "fortuan-web/new", r.base / "fortuan-web/state"); };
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
  check(got(r.base / "fortuan-web/rate").size() > 3, "it is told how fast the sound card runs");
  check(got(r.base / "fortuan-web/buttons") == "left\n", "and that its window buttons are on the left");
  r.png("web-2-open");
  {  // two seconds of a tone, as the sound server writes them; heard at the volume, and gone when the web is
    const int fd = ::open((r.base / "fortuan-web/sound").c_str(), O_WRONLY | O_NONBLOCK);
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
    check(r.until([&] { return asked() == "close\n" && got(r.base / "fortuan-web/state") == "none\n"; }), "Live closes the web");
    r.click(button());
    r.settle(.3);
    check(asked() == "close\n", "and it does not open while Live is on");
    A->livePlay().setOn(false, 0);
    r.sys->played();
  } else check(false, "Live could not be switched on here");
}
void filesAndWeb(const std::string& out, const std::string& theme) { Rig r(out, theme); run(r); web(r); }

}  // namespace

int main(int argc, char** argv) {
  std::string out = "os-out", theme, only;  // --only outputs: that part alone
  for (int i = 1; i + 1 < argc; ++i) {
    if (!std::strcmp(argv[i], "--out")) out = argv[++i];
    else if (!std::strcmp(argv[i], "--theme")) theme = argv[++i];
    else if (!std::strcmp(argv[i], "--only")) only = argv[++i];
  }
  fs::create_directories(out);
  for (auto& [name, f] : std::initializer_list<std::pair<const char*, void (*)(const std::string&, const std::string&)>>{{"files", filesAndWeb}, {"settings", input}, {"first", firstStart}, {"outputs", outputs}})
    if (only.empty() || only == name) f(out, theme);
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  std::fflush(nullptr);
  _exit(gFails ? 1 : 0);
}
