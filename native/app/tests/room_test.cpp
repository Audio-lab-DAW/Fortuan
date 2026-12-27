// Fortuan Native: room correction in the whole app (docs/native-ui/room-correction.md): the window's three steps, places, what is kept.
// With 421Thalamus in real time on its null device, whose input is a cable from its output.
//   fortuan_native_room_test --out DIR [--theme NAME]     (exit 0 = every check passed)
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/room_fix.h"
#include "core/sound_cards.h"
#include "core/sound_page.h"
#include "core/ui/widgets.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "song/engine.h"

namespace fs = std::filesystem;
using namespace fn;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void saveFileDialog(const std::string& s, std::function<void(std::string)> done) override { done(dir + "/" + fs::path(s).filename().string()); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
  std::atomic<bool> woken{false};
  void wakeFromThread() override { woken = true; }
};

struct App {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  std::string out;
  double now = 0;
  const bool real;
  const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  int drawn = 0;
  const int W = 1500, H = 1000;
  App(const std::string& o, const std::string& theme, bool realTime = false) : out(o), real(realTime) {
    host.dir = o + "/state";
    fs::create_directories(host.dir);
    app = std::make_unique<AppCore>(host, 0, false);
    if (!theme.empty()) app->frame().prefs.set("look.theme", frame::Json(theme));
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
    settle(0.2);
    check(app->newSong(""), "a new song");
    app->showArrangement(true);
    app->showDevices(true);
    settle(0.4);
  }
  void frame() {
    if (real) {
      std::this_thread::sleep_for(std::chrono::milliseconds(8));
      now = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    } else now += 1 / 60.0;
    if (host.woken.exchange(false)) app->engineReady();
    if (!app->needsFrame(now)) return;
    ++drawn;
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now);
    app->frameDone({2.0, -1, 1000 / 60.0});
  }
  void settle(double s = 0.3) { until(nullptr, s); }
  void png(const std::string& n) {
    SkPixmap pm;
    SkFILEWStream f((out + "/" + n).c_str());
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  }
  void ev(PointerEvent::Kind k, SkPoint p, int button = 0, int clicks = 1, uint32_t mods = 0) {
    app->pointer({k, p.x(), p.y(), button, clicks, mods});
    settle(0.05);
  }
  void click(SkPoint p, int button = 0, int times = 1) {
    ev(PointerEvent::Move, p);
    for (int k = 1; k <= times; ++k) { ev(PointerEvent::Down, p, button, k); ev(PointerEvent::Up, p, button, k); }
    settle(0.2);
  }
  ui::View* in(ui::View* v, const std::string& label) {
    if (v->hidden()) return nullptr;
    if (v->describe() == label) return v;
    for (auto& k : v->children()) if (ui::View* r = in(k.get(), label)) return r;
    return nullptr;
  }
  ui::View* find(const std::string& label) {
    auto L = app->ui().layers();
    for (size_t i = L.size(); i-- > 0;) if (ui::View* r = in(L[i], label)) return r;
    return nullptr;
  }
  void run(const std::string& id) { app->frame().cmds.run(id); settle(0.4); }
  // playing, until `is` or so many seconds of the song have gone by
  bool until(const std::function<bool()>& is, double most) {
    for (const double end = now + most; now < end && !(is && is());) frame();
    return is && is();
  }
  bool said(const std::string& what) { return find(what) != nullptr; }
};
SkPoint mid(const SkRect& r) { return {r.centerX(), r.centerY()}; }
}  // namespace


int main(int argc, char** argv) {
  std::string out = "room-out", theme;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") out = argv[i + 1];
    if (std::string(argv[i]) == "--theme") theme = argv[i + 1];
  }
  std::error_code ec;
  fs::remove_all(out + "/state", ec);
  fs::create_directories(out);
#if defined(FN_ENGINE)
  song::useThalamus();
  const bool engine = true;
#else
  const bool engine = false;
#endif
  const std::string kept = out + "/state/rooms.json";
  {
    App a(out, theme, true);
    RoomFix& r = a.app->room();
    check(!r.place() && !r.heard(), "no room to begin with");
    a.run("room.correct");
    check(a.find("room correction") || a.find("room from above"), "the command opens the window");
    a.png("room-1-microphone.png");
    if (engine) {
      a.until([&] { return a.app->sound()->volume().name != "No output found"; }, 3);
      r.level = -32;
      a.click(mid(a.find("Measure")->winRect()));
      check(r.sweeping(), "Measure plays the sweep");
      a.settle(2.2);
      a.png("room-2-measuring.png");
      check(a.until([&] { return !r.sweeping(); }, 12) && r.spots() == 1, "one spot is heard  " + r.trouble());
      a.settle(0.2);
      a.png("room-3-spot.png");
      a.click(mid(a.find("Measure")->winRect()));
      a.settle(0.5);
      a.click(mid(a.find("Stop")->winRect()));
      check(!r.sweeping() && r.spots() == 1, "Stop: the spot does not count");
      a.settle(0.5);
      check(!a.app->arrangement()->playing(), "the song stands");
      a.click(mid(a.find("Enough")->winRect()));
    } else {  // no engine: what it would say
      const auto say = [&](double tilt) {
        frame::Json j = frame::Json::object(), d = frame::Json::array(), c = frame::Json::array();
        for (int i = 0; i < al::room::kPoints; ++i) {
          const double hz = al::room::pointHz(i);
          d.push(-30 + tilt + al::room::bellDb({62, 8, 1.3}, hz, 48000) + al::room::bellDb({145, -4, 1.4}, hz, 48000) + al::room::bellDb({285, 5, 1.6}, hz, 48000) - (hz < 40 ? (40 - hz) : 0));
          c.push(50.0);
        }
        j.set("ev", "roomsweep").set("ok", true).set("fault", "").set("db", std::move(d)).set("clean", std::move(c));
        return j;
      };
      a.app->sound()->onRoom(say(0));
      check(r.spots() == 0, "an answer nobody waits for does not count");
    }
    if (engine) {
      check(r.place() && r.place()->name == "Room 1" && r.on(), "Enough makes a place, and it is on");
      check(r.place()->fit.bells.empty() || r.place()->fit.trim > -8, "a cable needs next to nothing");
      a.settle(0.3);
      a.png("room-4-result.png");
      check(a.find("room before and after") != nullptr, "the result is on screen");
      r.setTarget(2);
      check(r.heard(), "more bass: the engine has a correction");
      r.setAmount(0.5);
      r.rename("The Club");
      a.settle(0.3);
      a.png("room-5-more-bass.png");
      a.app->frame().prefs.set("audio.bitPerfect", frame::Json(true));
      check(!r.heard() && !r.why().empty(), "bit-perfect: nothing in between");
      a.app->frame().prefs.set("audio.bitPerfect", frame::Json(false));
      check(r.heard(), "and back");
      r.setOn(false);
      check(!r.heard(), "off: the sound as it was");
      r.setOn(true);
    }
    a.run("room.correct");
    check(!a.find("room from above") && !a.find("room before and after"), "the command shuts the window");
    a.settle(0.2);
  }
  if (engine) {
    check(fs::exists(kept), "kept in the settings folder");
    App a(out, theme, true);
    RoomFix& r = a.app->room();
    a.until([&] { return r.heard(); }, 3);
    check(r.place() && r.place()->name == "The Club" && r.place()->target == 2 && r.place()->amount == 0.5, "the next start knows the place");
    check(r.heard(), "and it is heard again");
    r.remove();
    check(!r.place() && !r.heard(), "deleted: nothing is left of it");
#ifndef _WIN32
    // ---- several sound cards: the engine's two pretend ones
    SoundCards& c = a.app->cards();
    a.run("audio.cards");
    check(a.find("Line them up") != nullptr, "Several sound cards opens");
    const auto L = c.cards();
    check(L.size() == 2 && L[0].on && !L[1].on, "two cards, the one in use leads");
    if (L.size() == 2) {
      a.click(mid(a.find(L[1].name)->winRect()));
      check(c.along() == 1, "a click switches the second one on");
      const auto inStep = [&](const std::string& u) { const auto* s = c.state(u); return s && s->state == "in step"; };
      check(a.until([&] { return inStep(L[1].uid); }, 6), "it is in step");
      a.settle(1);
      a.png("cards-1.png");
      a.click(mid(a.find("Line them up")->winRect()));
      check(c.lining(), "a line-up begins");
      a.settle(0.5);
      a.png("cards-2-lining.png");
      check(a.until([&] { return !c.lining(); }, 12) && c.note().find(L[1].name) != std::string::npos, "the cable hears only the first one, and it says so: " + c.note());
      a.click(mid(a.find("Let it lead")->winRect()));
      check(a.until([&] { return c.leader() == L[1].uid && inStep(L[0].uid); }, 8), "the other one leads, the first follows");
      a.settle(0.8);
      a.png("cards-3-other-leads.png");
      c.setOn(L[0].uid, false);
      a.settle(0.6);
      check(c.along() == 0 && c.later() == 0, "back to one card");
    }
    a.run("audio.cards");
#endif
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
