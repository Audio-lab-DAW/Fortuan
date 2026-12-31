// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on Fortuan OS: the desktops that slide with the fingers (core/desktops.h), with pretended fingers and programs.
//   fortuan_native_desks_test --out DIR     (exit 0 = every check passed)
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/desktops.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "mixer/mixer.h"
#include "platform/fontmgr.h"
#include "platform/linux/main_thread.h"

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
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

constexpr SkColor kWeb = 0xff2060ff;
struct Pretend final : DeskSystem {  // two programs may fill the screen
  std::vector<uint64_t> full;
  uint64_t seen = 0, homes = 0;
  int begins = 0, ends = 0, drawn = 0;
  std::vector<uint64_t> programs() override { return full; }
  uint64_t front() override { return seen; }
  std::vector<DeskPanel> begin(uint64_t, uint64_t) override { ++begins; return {}; }
  void draw(SkCanvas* c, uint64_t, float x) override {
    ++drawn;
    SkPaint p;
    p.setColor(kWeb);
    c->drawRect(SkRect::MakeXYWH(x, 0, (float)c->getBaseLayerSize().width(), (float)c->getBaseLayerSize().height()), p);
  }
  void end(uint64_t f, uint64_t desk) override { ++ends; seen = f; homes = desk; }
};

struct Rig {
  std::string out;
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  Pretend* sys = nullptr;
  double now = 0, finger = 0;
  int frames = 0;
  static constexpr int W = 1280, H = 860;
  explicit Rig(const std::string& o) : out(o) {
    const fs::path base = fs::absolute(o) / "world";
    fs::remove_all(base);
    host.dir = (base / "settings").string();
    fs::create_directories(host.dir);
    app = std::make_unique<AppCore>(host, 0, false);
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
    app->showArrangement(true);
    settle(.5);
    app->newSong("beat");
    settle(.5);
    auto s = std::make_unique<Pretend>();
    sys = s.get();
    app->setDesktops(std::move(s));
    settle(3);
  }
  ~Rig() { app->setDesktops(nullptr); app->frame().shutdown(); }
  Desktops& d() { return *app->desktops(); }
  ui::MixerPanel* mix() { return app->arrangement()->mixer(); }
  void frame() {
    now += 1 / 60.0;
    std::vector<std::function<void()>> c;
    { std::lock_guard g(gM); c.swap(gCalls); }
    for (auto& f : c) f();
    if (!app->needsFrame(now)) return;
    ++frames;
    app->draw(surf->getCanvas(), W, H, 1, now);
    app->frameDone({2.0, -1, 1000 / 60.0});
  }
  void settle(double s = 1) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  void down() { finger = now; d().swipeBegin(finger); }
  void move(float mm, double secs) {  // to the left is less than 0
    const int n = std::max(1, (int)std::lround(secs * 60));
    for (int k = 0; k < n; ++k) { finger += 1 / 60.0; d().swipeMove(mm / n, 0, finger); frame(); }
  }
  void up(double rested = 0) { finger += rested; d().swipeEnd(finger, false); }
  void swipe(float mm, double secs = .15) { down(); move(mm, secs); up(); settle(); }
  SkColor at(int x, int y) { SkBitmap b; b.allocN32Pixels(1, 1); surf->readPixels(b, x, y); return b.getColor(0, 0); }
  std::vector<SkColor> row(int y, int by = 4) { std::vector<SkColor> v; for (int x = 0; x < W; x += by) v.push_back(at(x, y)); return v; }
  void png(const char* n) { SkPixmap pm; SkFILEWStream f((out + "/" + n + ".png").c_str()); if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {}); }
};
bool about(double a, double b, double by = .02) { return std::fabs(a - b) < by; }
}  // namespace

int main(int argc, char** argv) {
  std::string out = "desks-out";
  for (int i = 1; i + 1 < argc; ++i) if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
  fs::create_directories(out);
  Rig r(out);
  Desktops& d = r.d();
  check(!d.sliding() && d.place() == 0, "it starts on the song");
  check(r.mix()->hidden(), "the Mixer is closed at first");

  // ---- the picture follows the fingers
  const std::vector<SkColor> before = r.row(500, 1);
  r.down();
  r.move(-1.5f, .05);
  r.move(-35, .5);
  check(d.count() == 2, "without another program there are two: the song and the Mixer");
  check(d.sliding() && about(d.place(), .5), "35 mm are half a desktop (" + std::to_string(d.place()) + ")");
  r.png("1-half-way");
  const int mid = (int)std::lround(d.place() * (Rig::W + 20));
  const std::vector<SkColor> half = r.row(500);
  int same = 0, of = 0;
  for (int x = 0; x + mid < Rig::W; x += 4) { ++of; same += half[x / 4] == before[(size_t)(x + mid)]; }
  check(same > of * .97, "the song stands just that far to the left");
  r.move(20, .3);
  check(about(d.place(), .5 - 20 / 70.0), "turned back half way, it turns back too");
  const double held = d.place();
  r.settle(.5);
  check(d.place() == held && d.sliding(), "fingers that rest hold it where it is");
  r.move(-1, .02);
  r.up(.3);
  r.settle();
  check(!d.sliding() && d.place() == 0 && r.sys->homes == 0, "let go before the middle, it goes back to the song");
  check(r.mix()->hidden() && !r.mix()->onDesk(), "and the Mixer is closed as before");
  check(r.sys->begins == r.sys->ends, "every slide that began has ended");

  // ---- a flick, the Mixer over the whole window, and back
  r.swipe(-14, .08);
  check(d.place() == 1 && !d.sliding() && r.mix()->onDesk() && !r.mix()->hidden(), "a short flick goes to the Mixer");
  check(r.mix()->frame().width() >= Rig::W - 1, "the Mixer is as wide as the window");
  r.png("2-mixer");
  r.down();
  r.move(-120, .5);
  check(d.place() > 1 && d.place() < 1.13, "past the last one it gives way only a little (" + std::to_string(d.place()) + ")");
  r.up();
  r.settle();
  check(d.place() == 1, "and comes back to it");
  r.swipe(40, .2);
  check(d.place() == 0 && r.mix()->hidden() && !r.mix()->onDesk(), "back on the song the Mixer is closed again");
  r.down();
  r.move(-1.5f, .02);
  r.move(100, .5);
  check(d.place() <= 0 && d.place() > -.13, "past the first one too");
  r.up();
  r.settle();

  // ---- never past its place, never jumping
  r.down();
  r.move(-40, .1);
  r.up();
  double last = d.place(), jump = 0;
  bool over = false;
  int n = 0;
  while (d.sliding() && n < 200) { r.frame(); ++n; jump = std::max(jump, std::fabs(d.place() - last)); over |= d.place() > 1.0001; last = d.place(); }
  check(!over && jump < .14, "it comes to rest without shooting past or jumping (" + std::to_string(jump) + ")");
  check(n > 10 && n < 60, "in under a second (" + std::to_string(n) + " frames)");
  check(d.place() == 1, "on the Mixer");

  // ---- caught while it still moves
  r.down();
  r.move(30, .08);
  r.up();
  for (int k = 0; k < 4; ++k) r.frame();
  const double caught = d.place();
  r.down();
  r.move(-2, .03);
  check(d.sliding() && about(d.place(), caught, .2), "fingers catch it while it still moves");
  r.move(-60, .3);
  r.up();
  r.settle();
  check(d.place() == 1, "and take it back");

  // ---- closing the Mixer slides back; it was open over the song before
  r.app->arrangement()->toggleMixer();
  check(d.sliding(), "closing the Mixer slides");
  r.settle();
  check(d.place() == 0 && r.mix()->hidden(), "back to the song");
  r.app->arrangement()->toggleMixer();
  r.settle();
  const SkRect was = r.mix()->frame();
  r.swipe(-40);
  check(d.place() == 1 && r.mix()->onDesk(), "from the song with the Mixer open to the Mixer's desktop");
  r.swipe(40);
  check(!r.mix()->hidden() && r.mix()->frame() == was, "back, the Mixer stands open where it stood");
  r.app->arrangement()->toggleMixer();
  r.settle();

  // ---- other programs
  r.sys->full = {500};
  check(d.step(1) && d.sliding(), "a key slides too");
  r.settle();
  d.step(1);
  for (int k = 0; k < 6; ++k) r.frame();
  r.png("3-program");
  check(r.sys->drawn > 2, "a program is drawn while it slides in");
  r.settle();
  check(d.place() == 2 && r.sys->seen == 500 && d.covered(), "the program has the screen");
  check(!d.step(1), "behind it there is none");
  r.settle();
  r.sys->full = {};
  r.sys->seen = 0;
  d.seen();
  r.swipe(40);
  check(d.place() == 0 && !d.covered(), "it was closed: from the Mixer one goes on to the song");
  r.sys->seen = ~uint64_t(0);
  r.swipe(-40);
  check(d.place() == 0 && !d.sliding(), "a dialog holds everything where it is");
  r.sys->seen = 0;

  // ---- all desktops at once
  const auto lift = [&](float mm, double secs) {  // up is less than 0
    const int n = std::max(1, (int)std::lround(secs * 60));
    for (int k = 0; k < n; ++k) { r.finger += 1 / 60.0; d.swipeMove(0, mm / n, r.finger); r.frame(); }
  };
  const auto point = [&](PointerEvent::Kind kind, SkPoint p) { r.app->pointer({kind, p.x(), p.y(), 0, 1, 0}); };
  r.sys->full = {500};
  r.settle();
  const std::vector<SkColor> plain = r.row(500);
  r.down();
  lift(-1.6f, .03);
  lift(-22.5f, .4);
  check(d.showsAll() && about(d.back(), .5), "fingers up: half way after 22 mm (" + std::to_string(d.back()) + ")");
  r.png("4-all-half");
  lift(-30, .3);
  r.up(.2);
  r.settle();
  check(d.showsAll() && d.back() == 1 && !d.moving(), "all desktops stand there");
  r.png("5-all");
  r.frames = 0;
  r.settle(1);
  check(r.frames <= 2, "and ask for no frames (" + std::to_string(r.frames) + ")");
  const SkRect c0 = d.card(0), c1 = d.card(1), c2 = d.card(2), whole = SkRect::MakeWH(Rig::W, Rig::H);
  check(d.count() == 3 && whole.contains(c0) && whole.contains(c1) && whole.contains(c2) && !SkRect::Intersects(c0, c1) && !SkRect::Intersects(c1, c2) && !SkRect::Intersects(c0, c2), "side by side, none over another");
  check(about(c0.width() / c0.height(), (double)Rig::W / Rig::H, .01), "in the window's shape");
  check(r.at((int)c2.centerX(), (int)c2.centerY()) == kWeb, "the program's own picture");
  point(PointerEvent::Move, c1.center());
  point(PointerEvent::Down, c1.center());
  point(PointerEvent::Up, c1.center());
  check(d.sliding() && d.picked() == 1, "a click chooses the Mixer");
  double was0 = d.back();
  bool shrinks = true;
  for (int k = 0; k < 90 && d.sliding(); ++k) { r.frame(); shrinks &= d.back() <= was0 + 1e-9 && d.back() >= 0; was0 = d.back(); }
  r.settle();
  check(shrinks && !d.sliding() && d.place() == 1 && r.mix()->onDesk() && !r.mix()->hidden(), "it grows until it fills the screen (" + std::to_string(shrinks) + std::to_string(d.sliding()) + " " + std::to_string(d.place()) + " " + std::to_string(d.back()) + ")");
  r.app->arrangement()->toggleMixer();
  r.settle();
  check(d.place() == 0, "back on the song");
  d.all();
  r.settle();
  r.app->key({true, false, Key::Right, 0});
  r.app->key({true, false, Key::Right, 0});
  check(d.picked() == 2, "arrows choose too");
  r.app->key({true, false, Key::Enter, 0});
  r.settle();
  check(d.place() == 2 && r.sys->seen == 500 && d.covered(), "Enter goes to the program");
  r.sys->full = {};
  r.sys->seen = 0;
  d.seen();
  r.settle();
  if (r.mix()->onDesk()) { r.app->arrangement()->toggleMixer(); r.settle(); }
  d.all();
  r.settle();
  r.app->key({true, false, Key::Escape, 0});
  r.settle();
  check(!d.sliding() && d.place() == 0 && r.mix()->hidden() && r.sys->begins == r.sys->ends, "Escape goes back to where one was");
  r.down();
  lift(-1.6f, .03);
  lift(-10, .3);
  r.up(.2);
  r.settle();
  check(!d.sliding() && d.place() == 0, "let go before the middle: back as well");
  r.settle();
  const std::vector<SkColor> again = r.row(500);
  int equal = 0;
  for (size_t k = 0; k < plain.size(); ++k) equal += plain[k] == again[k];
  check(equal > (int)plain.size() * .97, "and the song looks as before (" + std::to_string(equal) + " of " + std::to_string(plain.size()) + ")");

  // ---- what is not ours
  r.down();
  for (int k = 0; k < 10; ++k) { d.swipeMove(-.5f, 5, r.finger += 1 / 60.0); r.frame(); }
  check(!d.sliding(), "a swipe downwards does nothing");
  r.up();
  d.swipeMove(-50, 0, r.finger);
  check(!d.sliding(), "without fingers nothing moves");

  // ---- at rest nothing runs
  r.settle(6);
  r.frames = 0;
  r.settle(5);
  const int with = r.frames;
  r.app->setDesktops(nullptr);
  r.settle(1);
  r.frames = 0;
  r.settle(5);
  check(with <= r.frames + 3, "at rest it asks for no frames (" + std::to_string(with) + " with, " + std::to_string(r.frames) + " without)");

  std::printf("%d of %d checks passed\n", gChecks - gFails, gChecks);
  return gFails ? 1 : 0;
}
