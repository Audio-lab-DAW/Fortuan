// Fortuan Native: the touch strip above the keyboard (touchbar/): the song page and its hand, the fixed buttons, volume and
// brightness, F1 to F12, the dark screen; and the way to a real Touch Bar, spoken with a pretend T1Bridge service.
//   fortuan_native_touchbar_test --out DIR [--socket PATH]     (exit 0 = every check passed)
//   --socket: no checks; shows the test song on the service at PATH for ten seconds (to try against T1Bridge's own code)
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "arrange/arrange.h"
#include "cmds/more_commands.h"
#include "core/app_core.h"
#include "core/sound_page.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "mixer/mixer.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "touchbar/bar.h"
#include "touchbar/t1bridge.h"

namespace fs = std::filesystem;
using namespace fn;
using tbar::Input;
using tbar::Light;

namespace {
int gFails = 0;
std::string gOut;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
std::string n1(double v) { char t[32]; std::snprintf(t, sizeof t, "%.3f", v); return t; }

struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  std::atomic<bool> ready{false};
  int usedN = 0;
  void requestFrame() override {}
  void wakeFromThread() override { ready = true; }
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  void used() override { ++usedN; }
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

// a strip that keeps what it is shown
struct Pretend : tbar::Strip {
  SkISize sz = SkISize::Make(2170, 60);
  int con = 1;
  bool isDark = false, isPlain = false;
  std::vector<Input> in;
  std::vector<uint32_t> px;
  int shows = 0;
  long long pixels = 0;
  SkIRect last = SkIRect::MakeEmpty();
  std::vector<int> keys;
  std::vector<std::pair<Light, bool>> lights;
  void start() override {}
  SkISize size() const override { return sz; }
  int connection() const override { return con; }
  bool plain() const override { return isPlain; }
  std::string signWords;
  bool canSign = false;
  void sign(const char* w, uint32_t) override { signWords = w ? w : ""; }
  bool signShown() const override { return canSign && !signWords.empty(); }
  bool dark() const override { return isDark; }
  void show(const SkPixmap& w, const SkIRect& r) override {
    px.resize((size_t)(sz.width() * sz.height()));
    // only what is said to have changed is taken over, as on the glass: a rectangle that is too small shows in the checks
    for (int y = r.top(); y < r.bottom(); ++y) std::memcpy(&px[(size_t)(y * sz.width() + r.left())], w.addr32(r.left(), y), (size_t)r.width() * 4);
    ++shows;
    pixels += (long long)r.width() * r.height();
    last = r;
  }
  bool take(Input& i) override { if (in.empty()) return false; i = in.front(); in.erase(in.begin()); return true; }
  void key(int c) override { keys.push_back(c); }
  bool has(Light) const override { return true; }
  void light(Light w, bool up) override { lights.push_back({w, up}); }
};

const char* kSong = R"({"bpm":120,"loop":{"on":true,"start":64,"end":128},"sections":[
  {"name":"Intro","start":0,"len":32,"color":"#4cc9f0"},{"name":"Build","start":32,"len":32,"color":"#ffd166"},
  {"name":"Drop","start":64,"len":64,"color":"#f72585"},{"name":"Break","start":128,"len":48,"color":"#80ed99"},{"name":"Outro","start":176,"len":32,"color":"#b583ff"}],"tracks":[)";

struct Rig {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  ui::ArrangeScreen* A = nullptr;
  song::Song* S = nullptr;
  Pretend* strip = nullptr;
  double now = 0;
  static constexpr int W = 1440, H = 900;
  explicit Rig(const std::string& d) {
    fs::create_directories(d + "/settings");
    host.dir = d + "/settings";
    app = std::make_unique<AppCore>(host, 50, false);
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
    app->showArrangement(true);
    A = app->arrangement();
  }
  ~Rig() { app->frame().shutdown(); }
  void pretend(bool mac = false) {
    auto s = std::make_unique<Pretend>();
    if (mac) s->isPlain = true, s->sz = SkISize::Make(1370, 60);
    strip = s.get();
    app->setTouchBar(std::move(s));
  }
  void open(int tracks = 12) {
    static const char* cols[] = {"#f72585", "#4cc9f0", "#80ed99", "#ffd166", "#b583ff", "#ff8c42", "#3a86ff", "#ef476f"};
    std::string t = kSong;
    for (int i = 0; i < tracks; ++i) {
      t += std::string(i ? "," : "") + "{\"id\":\"t" + std::to_string(i) + "\",\"kind\":\"inst\",\"name\":\"T\",\"color\":\"" + cols[i % 8] + "\",\"vol\":0.8,\"pan\":0,\"fx\":[]," + (i == 4 ? "\"mute\":true," : "") + "\"clips\":[";
      bool first = true;
      for (int b = (i * 16) % 48; b + 16 <= 208; b += 16 * (1 + (i * 7 + b / 16) % 3 / 2)) {
        t += std::string(first ? "" : ",") + "{\"id\":\"c" + std::to_string(i) + "_" + std::to_string(b) + "\",\"name\":\"n\",\"start\":" + std::to_string(b) + ",\"len\":" + std::to_string(i % 3 ? 16 : 8) + ",\"off\":0,\"notes\":[{\"s\":0,\"l\":2,\"p\":57,\"v\":0.8}]}";
        first = false;
      }
      t += "]}";
    }
    fm::Value v;
    std::string err;
    if (!fm::json::read(t + "]}", v, err)) { check(false, "the test song reads: " + err); return; }
    auto s = std::make_unique<song::Song>();
    s->openValue(v, "touch bar test");
    A->openSong(std::move(s));
    S = A->song();
    settle();
  }
  void frame(double dt = 1 / 60.0) {
    now += dt;
    if (host.ready.exchange(false)) app->engineReady();
    if (!app->needsFrame(now)) return;
    app->prepare(W, H, 1, now);
    app->draw(surf->getCanvas(), W, H, 1, now);
    app->frameDone({2.0, -1, dt * 1000});
  }
  void settle(double s = .3) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  void touch(std::vector<tbar::Finger> f, bool fnKey = false) { strip->in.push_back({std::move(f), fnKey}); app->engineReady(); frame(); }
  void lift() { touch({}); settle(.05); }
  float px(double beat) const {  // where a beat stands on the strip, its pixels (the page's own sums, worked out here again)
    const SkRect q = app->touchBar()->room();
    return (q.left() + 3 + (float)(beat / (S->allEnd + 4)) * (q.width() - 6)) * 2;
  }
  // where a beat stands while a finger that came down at `at` spreads 16 bars of 4 beats around it
  float spread(double beat, double at) const { return px(at) + (float)((beat - at) / 64) * (app->touchBar()->room().width() - 6) * 2; }
  float mid(const std::string& name) const { return app->touchBar()->where(name).centerX() * 2; }
  bool has(const std::string& name) const { return !app->touchBar()->where(name).isEmpty(); }
  void tap(const std::string& name, bool fnKey = false) { touch({{1, mid(name), 30}}, fnKey); touch({}, fnKey); settle(.1); }
  void tapAt(float x) { touch({{1, x, 30}}); lift(); }
  void page(const std::string& name) { tap("Pages"); tap(name); settle(.1); }
  float inRoom(float part) const { const SkRect q = app->touchBar()->room(); return (q.left() + q.width() * part) * 2; }
  void slide(float a, float b) { touch({{1, a, 30}}); for (int i = 1; i <= 8; ++i) touch({{1, a + (b - a) * (float)i / 8, 30}}); }
  uint32_t at(float x, float y) const { return strip->px[(size_t)((int)y * 2170 + (int)x)] & 0xffffff; }
  float white() const {  // the playhead: the middle of the first four columns that are white from top to bottom
    for (int x = (int)(app->touchBar()->room().left() * 2); x < 2080; ++x) { bool all = true; for (int y = 0; y < 60 && all; ++y) all = at((float)x, (float)y) == 0xffffff; if (all) return (float)x + 2; }
    return -1;
  }
  bool whole(const std::string& what) {  // what the changed parts added up to is what a fresh picture shows
    const auto had = strip->px;
    ++strip->con;
    app->engineReady();  // at the same moment, so that a playing song has not moved on
    const bool same = had == strip->px;
    check(same, what + ": the parts that were sent add up to the whole picture");
    return same;
  }
  void shot(const std::string& name) const {
    const SkPixmap pm(SkImageInfo::MakeN32Premul(strip->sz), strip->px.data(), (size_t)strip->sz.width() * 4);
    SkFILEWStream f((gOut + "/" + name + ".png").c_str());
    SkPngEncoder::Encode(&f, pm, {});
  }
};

void testPage() {
  Rig r(gOut + "/page");
  r.pretend();
  r.open();
  check(r.strip->shows > 0 && r.S->sections.size() == 5, "the song is on the strip");
  r.shot("1-song");
  r.A->locate(100);
  r.settle();
  check(std::fabs(r.white() - r.px(100)) <= 2, "the playhead stands at beat 100: " + n1(r.white()) + ", " + n1(r.px(100)));
  r.whole("playhead moved");
  r.shot("2-played");

  // nothing happens: nothing is drawn
  int n = r.strip->shows;
  r.settle(2);
  check(r.strip->shows == n, "a still song sends nothing");

  // playing: only as often as the line moves by a pixel, and only a narrow piece
  r.A->play(100);
  r.settle(.3);
  n = r.strip->shows;
  const long long p0 = r.strip->pixels;
  const double b0 = r.A->playBeat();
  r.settle(5);
  const double beats = r.A->playBeat() - b0, moved = r.px(r.A->playBeat()) - r.px(b0);
  const int sent = r.strip->shows - n;
  std::printf("     5 s of playing: %.1f beats, %.0f pixels, %d pictures, %lld pixels each\n", beats, moved, sent, (r.strip->pixels - p0) / std::max(1, sent));
  check(beats > 5 && sent <= moved + 2 && sent >= moved - 2, "one picture for each pixel the playhead moves");
  check((r.strip->pixels - p0) / std::max(1, sent) < 60 * 24, "of a narrow piece");
  r.whole("while it played");

  // a touch while it plays: the 16 bars around the finger spread, the music goes on, and the jump comes with the next bar
  r.A->play(100);
  r.settle(.2);
  double was = r.A->playBeat();
  r.touch({{1, r.px(33), 30}});
  r.settle(.2);
  r.shot("3-finger-spreads");
  r.whole("under a finger");
  check(r.A->playing() && std::fabs(r.A->playBeat() - was) < 2, "it plays on under a finger");
  r.lift();
  check(r.A->playBeat() < 104 && r.A->playBeat() > 100, "and after it, until the bar is over: " + n1(r.A->playBeat()));
  r.shot("4-waits-for-the-bar");
  r.whole("while a jump waits");
  double last = r.A->playBeat();
  for (int i = 0; i < 300 && r.A->playBeat() > 90; ++i) { last = r.A->playBeat(); r.frame(); }
  check(last > 103.8 && last < 104.1 && r.A->playBeat() >= 32 && r.A->playBeat() < 32.2, "from bar line " + n1(last) + " to " + n1(r.A->playBeat()));
  r.whole("after a jump");
  {  // the beat goes on without a step: as far behind the new bar line as it was behind the old one
    r.A->locate(100);
    r.settle(.2);
    r.tapAt(r.px(33));
    const double b0 = r.A->playBeat(), t0 = r.now;
    r.settle(3);
    const double due = b0 + (r.now - t0) * 2;  // 120 a minute
    check(std::fabs((r.A->playBeat() - 32) - (due - 104)) < .06, "in time: " + n1(r.A->playBeat() - 32) + ", " + n1(due - 104));
  }
  r.A->locate(125);  // a loop that ends at that bar line: the jump wins
  r.settle(.1);
  r.tapAt(r.px(1));
  r.settle(2.2);
  check(r.A->playBeat() < 8, "at the end of the loop too: " + n1(r.A->playBeat()));
  r.A->locate(100);
  r.settle(.2);
  r.tapAt(r.px(33));
  r.A->stop();
  r.settle(.1);
  r.A->play(100);
  r.settle(2.5);
  check(r.A->playBeat() > 103, "Stop takes a waiting jump away: " + n1(r.A->playBeat()));
  was = r.A->playBeat();  // Fn under a finger: given up, nothing jumps
  r.slide(r.px(60), r.px(70));
  r.touch({{1, r.px(70), 30}}, true);
  r.touch({{1, r.px(70), 30}}, false);
  r.lift();
  r.settle(2.5);
  check(r.A->playing() && r.A->playBeat() > was, "Fn gives a touch up: " + n1(r.A->playBeat()));
  r.A->stop();
  r.settle();

  // stopped: the playhead goes to the bar that was touched, and with a slide to single beats
  r.touch({{1, r.px(81), 30}});
  check(std::fabs(r.A->playBeat() - 80) < 1e-6, "stopped, it goes there at once: " + n1(r.A->playBeat()));
  const float to = r.spread(87.1, 81);
  r.touch({{1, to, 30}});
  r.shot("4b-slide-to-a-beat");
  check(std::fabs(r.A->playBeat() - 87) < 1e-6, "and a slide aims at beats: " + n1(r.A->playBeat()));
  r.touch({{1, to, 30}, {2, r.px(180), 30}});  // a second finger, or the other hand
  r.touch({{1, to, 30}, {2, r.px(120), 30}});
  check(std::fabs(r.A->playBeat() - 87) < 1e-6, "a second finger does nothing");
  r.lift();
  check(!r.A->playing() && std::fabs(r.A->playBeat() - 87) < 1e-6 && !r.A->holdingPlayhead(), "and stays there");
  check(std::fabs(r.white() - r.px(87)) <= 2, "the whole song is back");
  r.slide(r.px(200), 2169);
  check(r.A->playBeat() <= r.S->allEnd + 1e-6 && r.A->playBeat() > 200, "past the end it stays at the end: " + n1(r.A->playBeat()));
  r.lift();
  r.whole("stopped slides");

  // an edit shows, a song without parts and one with many tracks too
  n = r.strip->shows;
  r.A->toggleTrack(0, "mute");
  r.settle();
  check(r.strip->shows > n, "a muted track is drawn again");
  r.whole("after an edit");
  r.open(60);
  r.shot("6-sixty-tracks");
  r.whole("another song");
}

void testButtons() {
  Rig r(gOut + "/buttons");
  r.pretend();
  r.open();
  auto& K = r.strip->keys;
  r.touch({{1, 40, 30}});
  check(K == std::vector<int>{tbar::kEsc}, "Esc");
  r.shot("7-esc-down");
  r.lift();
  K.clear();
  r.touch({}, true);
  r.shot("5-fn");
  check(r.has("Undo") && r.has("Quantize") && !r.has("F1"), "Fn brings Fortuan's own buttons");
  const bool loop = r.S->loopOn;
  r.tap("Loop", true);
  check(r.S->loopOn != loop, "Loop switches the loop");
  r.shot("5b-fn-loop-off");
  r.tap("Loop", true);
  check(K.empty(), "and no F key was sent");
  r.touch({{1, r.mid("F1\u2013F12"), 30}}, true);
  check(K.empty() && r.has("F12"), "the last one shows the F keys, and is none itself");
  r.touch({}, true);
  r.shot("5c-f-keys");
  for (int i = 0; i < 12; ++i) { r.touch({{1, r.mid("F" + std::to_string(i + 1)), 30}}, true); r.touch({}, true); }
  check(K == std::vector<int>(std::begin(tbar::kF), std::end(tbar::kF)), "F1 to F12");
  r.touch({}, false);
  r.touch({}, true);
  check(r.has("Undo") && !r.has("F1"), "Fn starts with Fortuan's buttons again");
  r.touch({}, false);
  r.settle(.1);
  r.whole("after Fn");
  // the panel
  const float more = 2170 - 40;
  r.touch({{1, more, 30}});
  r.lift();
  check(r.app->touchBar()->panelOpen(), "the speaker opens volume and brightness");
  r.shot("8-volume");
  auto& L = r.strip->lights;
  const float x0 = 2170 - 84 - 12 - 840;
  for (int i = 0; i < 4; ++i) { r.touch({{1, x0 + 44 + (float)i * 100, 30}}); r.lift(); }
  check(L == decltype(r.strip->lights){{Light::Screen, false}, {Light::Screen, true}, {Light::Keys, false}, {Light::Keys, true}}, "the four light buttons");
  L.clear();
  r.touch({{1, x0 + 144, 30}});
  r.settle(1);
  r.lift();
  const size_t held = L.size();
  r.settle(.5);
  check(held >= 5 && held <= 8 && L.size() == held, "a held one repeats and stops with the lift: " + std::to_string(held));
  const float s0 = x0 + 400 + 68, s1 = 2170 - 96 - 24;
  r.touch({{1, s1, 30}});
  r.touch({{1, (s0 + s1) / 2, 30}});
  r.settle(.1);
  check(std::fabs(r.app->sound()->volume().v - .5) < .01, "the volume follows the finger: " + n1(r.app->sound()->volume().v));
  r.shot("9-volume-half");
  r.lift();
  r.whole("the volume");
  r.settle(8);
  check(!r.app->touchBar()->panelOpen(), "the panel closes by itself");
  r.whole("after the panel");

  // dark
  r.strip->isDark = true;
  r.app->engineReady();
  r.settle(.1);
  check(std::all_of(r.strip->px.begin(), r.strip->px.end(), [](uint32_t p) { return (p & 0xffffff) == 0; }), "a dark screen darkens the strip");
  const double at = r.A->playBeat();
  const int used = r.host.usedN;
  K.clear();
  r.touch({{1, 40, 30}});
  r.lift();
  check(K.empty() && r.A->playBeat() == at && r.host.usedN == used + 1, "the first touch only brings the light back");
  check((r.at(r.px(at), 30)) == 0xffffff, "and the song is there again");
  r.strip->isDark = false;
  r.app->engineReady();
  r.strip->sz = SkISize::MakeEmpty();
  r.app->engineReady();
  r.settle(.1);
  r.strip->sz = SkISize::Make(2170, 60);
  ++r.strip->con;
  r.app->engineReady();
  r.settle(.1);
  check(r.white() > 0, "it goes away and comes back");
}

void testPages() {
  Rig r(gOut + "/pages");
  r.pretend();
  r.open();
  tbar::Bar& B = *r.app->touchBar();
  auto run = [&](const char* id) { r.app->frame().cmds.run(id); r.settle(.3); r.S = r.A->song(); };
  r.tap("Play");
  check(r.A->playing(), "Play plays");
  r.shot("10-plays");
  r.tap("Play");
  check(!r.A->playing(), "and stops");
  r.tap("Pages");
  r.shot("11-list");
  for (int i = 0; i < tbar::kKinds; ++i) check(r.has(tbar::pageName((tbar::Kind)i)), std::string("the list has ") + tbar::pageName((tbar::Kind)i));
  r.whole("the list");
  r.settle(8);
  check(!r.has("Volumes"), "it goes away by itself");

  r.A->selectTrack(0);
  r.settle(.1);
  r.page("Volumes");
  check(B.kind() == tbar::Kind::Volumes, "Volumes");
  r.shot("12-volumes");
  const auto vol = [&](int t) { return r.S->tracks[(size_t)t].vol; };
  const float f0 = r.inRoom(.1f);  // on the first fader, behind the arrow
  const bool m0 = r.S->tracks[0].mute;
  const double v0 = vol(0);
  r.tapAt(f0);
  r.settle(.1);
  check(r.S->tracks[0].mute != m0 && vol(0) == v0, "a tap mutes and leaves the volume");
  r.shot("13-muted");
  r.tapAt(f0);
  r.settle(.1);
  check(r.S->tracks[0].mute == m0, "and again");
  r.slide(f0, f0 - 60);
  r.lift();
  r.settle(.2);
  check(vol(0) < v0 - .02 && r.S->tracks[0].mute == m0, "a slide turns it down: " + n1(v0) + ", " + n1(vol(0)));
  run("edit.undo");
  check(std::fabs(vol(0) - v0) < 1e-6, "as one step to undo: " + n1(vol(0)));
  r.tapAt(r.inRoom(.99f));
  r.shot("14-volumes-on");
  r.whole("Volumes");
  r.A->play(64);
  r.settle(1);
  r.whole("Volumes while it plays");
  const int s0 = r.strip->shows;
  r.settle(1);
  check(r.strip->shows - s0 <= 32, "levels at most 30 times a second: " + std::to_string(r.strip->shows - s0));
  r.A->stop();
  r.settle(2);
  const int s1 = r.strip->shows;
  r.settle(2);
  check(r.strip->shows == s1, "and nothing when it is still");

  r.page("Launch");
  r.A->play(8);
  r.settle(.3);
  r.tapAt(r.inRoom(.5f));  // the third of five parts: Drop
  check(r.A->playBeat() < 12, "Launch waits for the bar");
  r.shot("15-launch-waits");
  r.settle(2.2);
  check(r.A->playBeat() >= 64 && r.A->playBeat() < 70, "and goes on in the part: " + n1(r.A->playBeat()));
  r.shot("16-launch");
  r.whole("Launch");
  r.A->stop();
  r.settle(.2);
  r.tapAt(r.inRoom(.9f));
  check(std::fabs(r.A->playBeat() - 176) < 1e-6, "stopped it goes there: " + n1(r.A->playBeat()));

  r.page("Stage");
  r.A->play(70);
  r.settle(.5);
  r.shot("17-stage");
  r.whole("Stage");
  r.A->stop();
  r.settle(.2);

  r.page("Notes");
  r.shot("18-notes");
  r.touch({{1, r.inRoom(.2f), 50}, {2, r.inRoom(.3f), 50}, {3, r.inRoom(.42f), 50}});
  r.settle(.1);
  r.shot("19-chord");
  r.whole("Notes");
  r.lift();
  r.tapAt(r.inRoom(.01f));
  r.shot("20-octave-lower");

  const int nt = cmds::addInstrumentTrack(*r.app, "venom");
  r.settle(.3);
  r.S = r.A->song();
  r.A->selectTrack(nt);
  r.settle(.2);
  const auto inst = [&] { std::string o; fm::json::write(o, r.S->trackValue(nt)); return o; };
  r.page("Device");
  r.shot("21-device");
  std::string had = inst();
  r.slide(r.inRoom(.2f), r.inRoom(.2f) + 50);
  r.lift();
  r.settle(.2);
  check(inst() != had, "a slide turns the device's first dial");
  r.shot("21b-dial-turned");
  r.page("Presets");
  r.shot("22-presets");
  r.whole("Presets");
  had = inst();
  r.slide(r.inRoom(.9f), r.inRoom(.3f));
  r.lift();
  r.settle(.2);
  check(inst() == had, "sliding through the presets loads none");
  r.tapAt(r.inRoom(.5f));
  r.settle(.3);
  check(inst() != had, "a touch loads one");
  check(r.at(r.inRoom(.5f), 6) == 0x64d2a0, "and it is the one that is lit");
  r.shot("22b-preset-loaded");
  r.whole("a preset");
  run("edit.undo");
  check(inst() == had, "and Undo takes it back");

  // it follows what is open
  if (!r.A->mixer()->hidden()) r.A->toggleMixer();
  r.settle(1);
  r.page("Song");
  r.A->toggleMixer();
  r.settle(1);
  check(B.kind() == tbar::Kind::Volumes, "the Mixer brings Volumes");
  r.page("Notes");
  r.settle(1);
  check(B.kind() == tbar::Kind::Notes, "a page picked by hand stays");
  r.A->toggleMixer();
  r.settle(1);
  check(B.kind() == tbar::Kind::Song, "without the Mixer the song is back");

  run("live.on");
  check(B.kind() == tbar::Kind::Stage && r.has("LIVE") && r.has("Lock"), "Live: the sign, the Stage page, the lock");
  check(!r.has("esc") && B.where("LIVE").left() == 0, "the sign stands where esc was");
  r.strip->keys.clear();
  r.tap("LIVE");
  check(r.strip->keys.empty(), "a touch on it does nothing");
  r.touch({{1, r.mid("LIVE"), 30}});
  r.settle(1.2);
  r.lift();
  check(r.strip->keys == std::vector<int>{tbar::kEsc}, "holding it for a second is one Escape");
  r.A->play(4);
  r.settle(.6);
  r.shot("23-live");
  r.touch({}, true);
  r.shot("24-live-fn");
  check(r.has("Next Part"), "Fn has the buttons of Live");
  r.touch({}, false);
  r.page("Launch");
  r.tapAt(r.inRoom(.5f));
  r.settle(.1);
  r.shot("25-live-launch");
  check(!r.A->livePlay().waiting().empty() || r.A->playBeat() >= 64, "a part is chosen in Live");
  r.whole("Live");
  check(r.has("Drop in 4") || r.has("Drop in 3") || r.has("Drop in 2") || r.has("Drop in 1"), "the countdown to the chosen part");
  r.settle(3);
  r.shot("25b-live-bars-left");
  check(r.has("16 bars left") || r.has("15 bars left"), "then the bars that are left of it");
  r.whole("the countdown");
  r.tap("Lock");
  check(B.locked(), "a touch shuts the page");
  r.shot("26-locked");
  const auto wait = r.A->livePlay().waiting();
  r.tapAt(r.inRoom(.9f));
  r.tap("Play");
  r.tap("Pages");
  check(r.A->playing() && !r.has("Volumes") && r.A->livePlay().waiting() == wait, "then page, Play and list do nothing");
  r.strip->keys.clear();
  r.touch({{1, 40, 30}});
  r.settle(1.2);
  r.lift();
  check(r.strip->keys.size() == 1, "Escape works");
  r.tap("Lock");
  check(B.locked(), "a short touch leaves it shut");
  r.touch({{1, r.mid("Lock"), 30}});
  r.settle(1.2);
  check(!B.locked(), "one second opens it");
  r.lift();
  check(!B.locked(), "and it stays open");
  r.tap("Lock");
  r.A->stop();
  run("live.on");
  check(!B.locked() && !r.has("LIVE") && !r.has("Lock") && B.kind() == tbar::Kind::Song, "after Live all is as before");
  r.whole("after Live");
}

// macOS: Esc, volume and the F keys are the system's, and Fortuan gets 685 points
void testPlain() {
  Rig r(gOut + "/plain");
  r.pretend(true);
  r.open();
  check(!r.has("esc") && !r.has("Volume") && r.has("Play"), "macOS keeps its own Esc and volume");
  r.shot("30-mac-song");
  r.tap("Pages");
  r.shot("31-mac-list");
  r.touch({{1, r.mid("Commands"), 30}});
  r.lift();
  check(r.has("Undo") && r.has("Pages"), "the list has the commands that Fn shows elsewhere");
  r.shot("32-mac-commands");
  const bool loop = r.S->loopOn;
  r.tap("Loop");
  check(r.S->loopOn != loop && r.has("Undo"), "they work, and stay");
  r.page("Volumes");
  r.shot("33-mac-volumes");
  check(!r.has("Undo"), "until a page is picked");
  r.whole("the macOS bar");
  r.app->frame().cmds.run("live.on");
  r.settle(.3);
  check(r.strip->signWords == "LIVE" && r.has("LIVE"), "macOS is asked to show the sign for its Esc; until it does it stands in Fortuan's part");
  r.page("Launch");
  r.shot("34-mac-live");
  r.strip->canSign = true;
  r.settle(.1);
  r.app->engineReady();
  r.settle(.1);
  check(!r.has("LIVE") && r.has("Play"), "then only there");
  r.shot("35-mac-live-on-esc");
  r.whole("the macOS bar in Live");
  r.app->frame().cmds.run("live.on");
  r.settle(.3);
  check(r.strip->signWords.empty(), "after Live Esc is back");
}

// ============================================================================================ T1Bridge's side, pretended
struct Service {
  std::string path;
  int listener = -1, client = -1;
  uint64_t features = 0x27;
  bool answers = true;
  std::atomic<bool> stop{false}, hold{false}, drop{false};
  std::mutex mu;
  std::string wrong;
  std::map<uint32_t, uint8_t*> bufs;
  std::map<uint32_t, bool> out;
  std::vector<uint32_t> glass = std::vector<uint32_t>(2170 * 60);
  int frames = 0, hellos = 0;
  std::vector<std::vector<uint8_t>> acts, say;
  std::vector<std::pair<uint32_t, uint64_t>> late;
  std::thread th;
  explicit Service(std::string p) : path(std::move(p)) {}
  void begin() {
    ::unlink(path.c_str());
    listener = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::strncpy(a.sun_path, path.c_str(), sizeof a.sun_path - 1);
    if (::bind(listener, (sockaddr*)&a, sizeof a) || ::listen(listener, 4)) check(false, "the pretend service listens");
    th = std::thread([this] { run(); });
  }
  ~Service() {
    stop = true;
    if (th.joinable()) th.join();
    hang();
    if (listener >= 0) ::close(listener);
    ::unlink(path.c_str());
  }
  void hang() { if (client >= 0) ::close(client); client = -1; for (auto& [i, p] : bufs) ::munmap(p, 2170 * 60 * 4); bufs.clear(); out.clear(); }
  template <class T> static void put(std::vector<uint8_t>& b, T v) { const size_t n = b.size(); b.resize(n + sizeof v); std::memcpy(&b[n], &v, sizeof v); }
  void send(uint16_t type, const std::vector<uint8_t>& body, uint32_t id) {
    std::vector<uint8_t> b{'T', '1', 'H', 'W'};
    put<uint16_t>(b, 1); put<uint16_t>(b, type); put<uint32_t>(b, (uint32_t)body.size()); put<uint32_t>(b, id);
    b.insert(b.end(), body.begin(), body.end());
    ::send(client, b.data(), b.size(), MSG_NOSIGNAL);
  }
  void bad(const std::string& w) { std::lock_guard<std::mutex> l(mu); wrong += w + "; "; }
  void release(uint32_t id, uint64_t frame) { out[id] = false; std::vector<uint8_t> b; put(b, id); put(b, frame); send(0x9001, b, 0); }
  void got(const uint8_t* b, size_t n, int file) {
    auto u16 = [&](size_t i) { uint16_t v; std::memcpy(&v, b + i, 2); return v; };
    auto u32 = [&](size_t i) { uint32_t v; std::memcpy(&v, b + i, 4); return v; };
    auto u64 = [&](size_t i) { uint64_t v; std::memcpy(&v, b + i, 8); return v; };
    if (n < 16 || std::memcmp(b, "T1HW", 4) || u16(4) != 1 || u32(8) != n - 16 || !u32(12)) { bad("a header"); return; }
    const uint16_t type = u16(6);
    const uint32_t id = u32(12);
    if ((file >= 0) != (type == 2)) bad("a file with the wrong message");
    const uint8_t* p = b + 16;
    const size_t len = n - 16;
    (void)p;
    if (type == 1) {
      ++hellos;
      if (len != 12 || u16(16) != 1 || u16(18)) bad("Hello");
      if (u64(20) & ~features) { std::vector<uint8_t> e; put<uint32_t>(e, 2); send(0x8003, e, id); hang(); return; }
      std::vector<uint8_t> a;
      put<uint16_t>(a, 1); put<uint16_t>(a, 0); put<uint32_t>(a, 2170); put<uint32_t>(a, 60); put<uint32_t>(a, 1); put<uint32_t>(a, 3);
      send(0x8001, a, id);
    } else if (type == 2) {
      struct stat st{};
      if (len != 16 || u32(20) != 2170 * 4 || u64(24) != 2170 * 240 || ::fstat(file, &st) || st.st_size != 2170 * 240) bad("RegisterBuffer");
      const int seals = ::fcntl(file, F_GET_SEALS);
      if ((seals & 7) != 7) bad("the seals");
      bufs[u32(16)] = (uint8_t*)::mmap(nullptr, 2170 * 240, PROT_READ, MAP_SHARED, file, 0);
      send(0x8002, {}, id);
    } else if (type == 3) {
      const uint32_t buf = u32(16), count = u32(28);
      if (len != 16 + count * 16 || !bufs.count(buf) || out[buf]) { bad("SubmitFrame"); return; }
      out[buf] = true;
      send(0x8002, {}, id);
      std::lock_guard<std::mutex> l(mu);
      for (uint32_t i = 0; i < count; ++i) {
        const size_t q = 32 + i * 16;
        const uint32_t x = u32(q), y = u32(q + 4), w = u32(q + 8), h = u32(q + 12);
        if (!w || !h || x + w > 2170 || y + h > 60) { wrong += "a rectangle; "; continue; }
        for (uint32_t r = y; r < y + h; ++r) std::memcpy(&glass[r * 2170 + x], bufs[buf] + (r * 2170 + x) * 4, w * 4);
      }
      ++frames;
      late.push_back({buf, u64(20)});
    } else {
      std::lock_guard<std::mutex> l(mu);
      acts.push_back({b + 6, b + 8});
      acts.back().insert(acts.back().end(), p, p + len);
      send(0x8002, {}, id);
    }
  }
  void run() {
    while (!stop) {
      if (drop.exchange(false)) hang();
      pollfd q[1] = {{client >= 0 ? client : listener, POLLIN, 0}};
      ::poll(q, 1, 5);
      if (client < 0) { if (answers && (q[0].revents & POLLIN)) client = ::accept(listener, nullptr, nullptr); continue; }
      if (q[0].revents) {
        uint8_t b[4096];
        alignas(cmsghdr) char extra[64];
        iovec io{b, sizeof b};
        msghdr m{};
        m.msg_iov = &io; m.msg_iovlen = 1; m.msg_control = extra; m.msg_controllen = sizeof extra;
        const ssize_t n = ::recvmsg(client, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n == 0) { hang(); continue; }
        int file = -1;
        if (n > 0) { if (cmsghdr* c = CMSG_FIRSTHDR(&m)) std::memcpy(&file, CMSG_DATA(c), sizeof file); got(b, (size_t)n, file); }
        if (file >= 0) ::close(file);
      }
      if (client < 0) continue;
      if (!hold) { for (auto& [id, f] : std::exchange(late, {})) release(id, f); }
      std::vector<std::vector<uint8_t>> s;
      { std::lock_guard<std::mutex> l(mu); s.swap(say); }
      for (auto& v : s) send(0x9002, v, 0);
    }
  }
  void touch(const std::vector<tbar::Finger>& f, bool fnKey = false, bool tip = true) {
    std::vector<uint8_t> b;
    put<uint64_t>(b, 1); put<uint8_t>(b, fnKey); put<uint8_t>(b, (uint8_t)f.size()); put<uint16_t>(b, 0);
    for (auto& q : f) { put<uint8_t>(b, (uint8_t)q.id); put<uint8_t>(b, tip); put<uint8_t>(b, 1); put<uint8_t>(b, 0); put<uint32_t>(b, (uint32_t)q.x); put<uint32_t>(b, (uint32_t)q.y); }
    std::lock_guard<std::mutex> l(mu);
    say.push_back(b);
  }
};

bool until(Rig& r, const std::function<bool()>& f, double secs = 8) {
  for (int i = 0; i < secs * 200; ++i) { if (f()) return true; r.frame(1 / 200.0); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
  return f();
}
bool sameGlass(Rig& r, Service& s) {
  const SkSurface* p = r.app->touchBar()->picture();
  SkPixmap pm;
  if (!p || !const_cast<SkSurface*>(p)->peekPixels(&pm)) return false;
  std::vector<uint32_t> want(2170 * 60);
  pm.readPixels(SkImageInfo::Make(2170, 60, kBGRA_8888_SkColorType, kPremul_SkAlphaType), want.data(), 2170 * 4);
  std::lock_guard<std::mutex> l(s.mu);
  return want == s.glass;
}

void testService() {
  const std::string dir = gOut + "/service";
  fs::create_directories(dir);
  const std::string sock = dir + "/t1.sock", dark = dir + "/fortuan.dark", left = dir + "/left";
  fs::remove(dark);
  fs::remove(left);
  Rig r(dir + "/app");
  r.open();
  tbar::T1Options o{sock, dark, "touch '" + left + "'"};
  r.app->setTouchBar(tbar::makeT1Strip(o));
  r.settle(.1);
  Service s(sock);
  s.features = 0x27 | 0x10;  // the keys' light, no light of the screen
  s.begin();
  check(until(r, [&] { return s.frames > 0; }), "a service that comes later is found");
  check(until(r, [&] { return sameGlass(r, s); }), "the glass shows the picture");
  check(s.hellos == 2, "it asks for less when a light is missing: " + std::to_string(s.hellos));
  // while the pictures are not given back, the newest one waits
  s.hold = true;
  for (int b = 0; b < 40; ++b) { r.A->locate(b * 4); until(r, [] { return false; }, .02); }
  const int f = s.frames;
  s.hold = false;
  check(until(r, [&] { return sameGlass(r, s); }), "a slow service gets the newest picture (" + std::to_string(f) + " sent for 40)");
  s.touch({{1, r.px(96), 30}});
  for (int i = 1; i <= 10; ++i) s.touch({{1, r.spread(96 + i, 96), 30}});
  check(until(r, [&] { return r.A->playBeat() == 106; }), "a slide on the glass moves the playhead: " + n1(r.A->playBeat()));
  s.touch({});
  s.touch({{3, 40, 30}}, false, false);  // over the glass, not on it
  s.touch({});
  s.touch({{3, 40, 30}});
  s.touch({});
  check(until(r, [&] { std::lock_guard<std::mutex> l(s.mu); return !s.acts.empty(); }), "Esc arrives");
  until(r, [] { return false; }, .1);
  check(s.acts == std::vector<std::vector<uint8_t>>{{4, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0}}, "once, in the words of T1Bridge");
  { std::ofstream(dark) << ""; }
  check(until(r, [&] { std::lock_guard<std::mutex> l(s.mu); return std::all_of(s.glass.begin(), s.glass.end(), [](uint32_t p) { return (p & 0xffffff) == 0; }); }), "the dark file darkens it");
  fs::remove(dark);
  check(until(r, [&] { std::lock_guard<std::mutex> l(s.mu); return s.glass[30 * 2170 + 40] != 0xff000000; }), "and it comes back with the screen");
  s.drop = true;
  const int had = s.hellos;
  check(until(r, [&] { return s.hellos > had && sameGlass(r, s); }), "a service that was started again gets everything again");
  check(!fs::exists(left), "nobody was sent away");
  // another program is being served: it is asked to leave
  r.app->setTouchBar(nullptr);
  until(r, [] { return false; }, .05);
  s.answers = false;
  r.app->setTouchBar(tbar::makeT1Strip(o));
  check(until(r, [&] { return fs::exists(left); }), "a service that is busy: the other program is asked to leave");
  s.answers = true;
  check(until(r, [&] { return sameGlass(r, s); }), "and Fortuan is next");
  r.app->setTouchBar(nullptr);
  check(s.wrong.empty(), "every message was right " + s.wrong);
}

void showOn(const std::string& sock) {
  Rig r(gOut + "/live");
  r.open();
  r.app->setTouchBar(tbar::makeT1Strip({sock, "", ""}));
  r.A->play(60);
  for (int i = 0; i < 600; ++i) { r.frame(); std::this_thread::sleep_for(std::chrono::milliseconds(16)); }
  std::printf("playhead at %.2f\n", r.A->playBeat());
}
}  // namespace

int main(int argc, char** argv) {
  gOut = "touchbar-out";
  std::string sock;
  for (int i = 1; i + 1 < argc; ++i) {
    if (!std::strcmp(argv[i], "--out")) gOut = argv[i + 1];
    if (!std::strcmp(argv[i], "--socket")) sock = argv[i + 1];
  }
  fs::create_directories(gOut);
  if (!sock.empty()) { showOn(sock); return 0; }
  testPage();
  testButtons();
  testPages();
  testPlain();
  testService();
  std::printf(gFails ? "FAIL: %d\n" : "PASS\n", gFails);
  return gFails ? 1 : 0;
}
