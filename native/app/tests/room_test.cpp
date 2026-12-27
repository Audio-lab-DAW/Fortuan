// Fortuan Native: room correction in the whole app (docs/native-ui/room-correction.md): the window, spots in any order, Apply, places, what is kept.
// With 421Thalamus in real time on its null device, whose input is a cable from its output.
//   fortuan_native_room_test --out DIR [--theme NAME]     (exit 0 = every check passed)
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "../dsp/al_base64.h"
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
    check(a.find("room from above") && a.find("room before and after"), "the command opens the window");
    a.png("room-1-empty.png");
    check(a.find("microphone level") && a.find("Which microphone") && !a.find("choice hear correction"), "input, its level and the question mark; nothing to compare yet");
    a.click(mid(a.find("Which microphone")->winRect()));
    check(a.find("microphone kinds") != nullptr, "the question mark shows the kinds of microphone");
    a.png("room-1b-microphones.png");
    check(!a.find("room from above"), "in the place of the room");
    a.click(mid(a.find("Which microphone")->winRect()));
    check(!a.find("microphone kinds") && a.find("room from above"), "and the room is back");
    if (engine) {
      a.until([&] { return a.app->sound()->volume().name != "No output found"; }, 3);
      r.level = -32;
      r.listen(true);
      check(a.until([&] { return r.live().step == "listen"; }, 2), "the microphone's level is shown before anything is measured");
      r.add();
      r.setSpeakers(1);  // the cable hears the left channel only
      r.setCount(3);
      r.setMic("measure");
      a.settle(0.2);
      a.click(mid(a.find("Measure")->winRect()));
      check(r.measuring() && !r.canApply(), "Measure plays the sweep");
      a.settle(3.5);
      const auto points = [&] { int n = 0; for (const auto& v : r.live().db) for (double d : v) n += std::isfinite(d); return n; };
      check(points() > 40 && points() < 200 && r.live().step == "sweep" && r.live().noise.size() == (size_t)al::room::kPoints, "the curve grows while it plays  " + std::to_string(points()));
      a.png("room-2-measuring.png");
      check(a.until([&] { return !r.measuring(); }, 12) && r.grade(0) == 3 && r.measured() == 1, "a spot is heard  " + r.trouble());
      check(r.canApply() && !r.applied() && !r.heard(), "one spot is enough to apply, and nothing sounds different before that");
      r.measure(2, 1);  // any spot, in any order
      check(a.until([&] { return !r.measuring(); }, 12) && r.grade(2) == 3 && r.grade(1) == 0, "the third spot before the second");
      r.measure(2, 2, true);
      check(a.until([&] { return !r.measuring(); }, 20) && r.takes(2) == 3, "two more passes, added to the first");
      a.settle(0.2);
      a.png("room-3-spots.png");
      a.click(mid(a.find("Measure again")->winRect()));
      a.settle(0.5);
      a.click(mid(a.find("Stop")->winRect()));
      check(!r.measuring() && r.takes(0) == 1, "Stop: the spot keeps what it had");
      r.setMic("phone");
      r.measure(1);
      a.settle(3.5);
      check(r.live().rush && points() > 200, "a phone is measured with noise: the whole curve while it plays");
      a.png("room-2b-noise.png");
      check(a.until([&] { return !r.measuring(); }, 12) && r.grade(1) == 3, "and the spot is heard  " + r.trouble());
      r.resetSpot(1);
      r.setMic("measure");
      r.measure(1);
      check(!r.live().rush, "a measuring microphone with the rising tone");
      std::string db, low = al::dsp::packInt16(std::vector<int16_t>((size_t)al::room::kLowLen, 0));
      for (int i = 0; i < al::room::kPoints; ++i) db += i ? ",-20" : "-20";
      a.app->sound()->onRoom(frame::Json::parse("{\"ev\":\"roomsweep\",\"ok\":true,\"sway\":-9,\"side\":[{\"db\":[" + db + "],\"clean\":[" + db + "],\"low\":\"" + low + "\",\"scale\":1}]}"));
      check(r.measuring() && r.live().rush && r.takes(1) == 0, "one that changes its loudness is caught, and measured again with noise");
      r.stop();
      a.settle(1);
      r.resetSpot(2);
      check(r.grade(2) == 0 && r.grade(0) == 3, "one spot is reset, the other stays");
      a.settle(0.5);
      check(!a.app->arrangement()->playing(), "the song stands");
      if (ui::View* h = a.find("choice hear correction")) {
        const SkRect q = h->winRect();
        a.click({q.right() - 12, q.centerY()});
        check(r.previews() && r.heard(), "After: heard before Apply");
        a.click({q.left() + 12, q.centerY()});
        check(!r.previews() && !r.heard(), "Before: as it was");
      } else check(false, "Before and After are there once a spot is measured");
      r.setTarget(2);
      check(!r.heard(), "a setting alone changes nothing you hear");
      r.preview(true);
      check(r.heard(), "unless you listen to it before Apply");
      r.preview(false);
      check(!r.heard(), "and then it is gone again");
      a.settle(0.2);
      a.click(mid(a.find("Apply")->winRect()));
      check(r.applied() && r.on() && r.heard() && !r.canApply(), "Apply: it sounds, and is on");
      check(r.place()->name == "Room 1" && r.place()->fit.trim > -12, "it is Room 1");
      r.compare(true);
      check(r.heard(), "compared: without it, as loud as with it");
      r.compare(false);
      r.check();
      check(a.until([&] { return !r.measuring(); }, 12) && r.checked().ok(), "a check through the correction  " + r.trouble());
      if (r.checked().ok()) {
        const auto& d = r.checked().side[0].db;
        const auto& w = r.place()->fit.side[0].correction;
        const auto k = [](double hz) { return (size_t)std::lround(al::room::pointOf(hz)); };
        const double got = d[k(80)] - d[k(1000)], want = w[k(80)] - w[k(1000)];
        check(std::fabs(got - want) < 1, "hears what the correction does to a straight cable  " + std::to_string(got) + " for " + std::to_string(want));
      }
      r.setAmount(0.5);
      check(r.stale() && r.heard(), "changed since: Apply changes");
      a.settle(0.2);
      a.png("room-4-changed.png");
      a.click(mid(a.find("Apply changes")->winRect()));
      check(!r.stale(), "applied again");
      r.rename("The Club");
      a.app->frame().prefs.set("audio.bitPerfect", frame::Json(true));
      check(!r.heard() && !r.why().empty(), "bit-perfect: nothing in between");
      a.app->frame().prefs.set("audio.bitPerfect", frame::Json(false));
      check(r.heard(), "and back");
      r.setOn(false);
      check(!r.heard(), "off: the sound as it was");
      r.setOn(true);
      std::ofstream(out + "/mic.txt") << "* made up\n20 -3\n100 0\n1000 0\n5000 1\n20000 4\n";
      check(!r.setMicFile(out + "/none.txt") && r.setMicFile(out + "/mic.txt") && r.place()->micName == "mic.txt" && r.stale(), "a microphone's own curve");
      r.setMicFile("");
      check(!r.stale(), "taken away again: as before");
    } else a.app->sound()->onRoom(frame::Json::parse("{\"ev\":\"roomsweep\",\"ok\":true}"));  // an answer nobody waits for
    a.run("room.correct");
    check(!a.find("room from above") && !a.find("room before and after"), "the command shuts the window");
    a.settle(0.2);
  }
  if (engine) {
    check(fs::exists(kept), "kept in the settings folder");
    App a(out, theme, true);
    RoomFix& r = a.app->room();
    a.until([&] { return r.heard(); }, 3);
    check(r.place() && r.place()->name == "The Club" && r.place()->target == 2 && r.place()->amount == 0.5 && r.grade(0) == 3 && r.grade(1) == 0 && !r.canApply(), "the next start knows the place, its spots and what was applied");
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
  {  // a place that 1.867 measured: one curve for both speakers
    std::string db, clean;
    for (int i = 0; i < al::room::kPoints; ++i) db += (i ? "," : "") + std::to_string(al::room::bellDb({80, 9, 3}, al::room::pointHz(i)) - 30), clean += i ? ",50" : "50";
    fs::remove_all(out + "/state", ec);
    fs::create_directories(out + "/state");
    std::ofstream(kept) << "{\"now\":0,\"places\":[{\"name\":\"Old\",\"output\":\"\",\"target\":0,\"amount\":1,\"spots\":[{\"db\":[" + db + "],\"clean\":[" + clean + "]}]}]}";
    App a(out, theme);
    RoomFix& r = a.app->room();
    check(r.place() && r.place()->name == "Old" && r.applied() && !r.stale() && r.measured() == 1, "a place of 1.867 opens, and what was applied stays");
    check(r.place() && r.place()->fit.ok && r.place()->fit.side.size() == 1 && r.place()->fit.side[0].correction[(size_t)std::lround(al::room::pointOf(80))] < -5, "its peak is still cut");
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
