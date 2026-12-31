// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Echo in the whole app: which notes echo, its picture, its buttons, the lamps that repair.
//   fortuan_native_echo_test --out DIR      (exit 0 = every check passed)
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "devices/dock.h"
#include "devices/echo_cells.h"
#include "devices/echo_song.h"
#include "devices/family.h"
#include "devices/song_link.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "scene.h"
#include "song/echo_parts.h"
#include "song/song.h"

namespace fs = std::filesystem;
using namespace fn;
using fm::Value;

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
  void saveFileDialog(const std::string&, std::function<void(std::string)> done) override { done(""); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};

// four notes over Am, then G: A, C and E, and a B after a long gap. The E and the B end a phrase
const char* kSong = R"({"bpm":120,"master":0,"mfx":[],
 "chords":[{"b":0,"l":2,"r":9,"q":"m"},{"b":2,"l":6,"r":7,"q":""}],
 "tracks":[
 {"id":"ta","name":"Lead","kind":"inst","color":"#7a8bff","vol":0.8,"pan":0,"inst":{"preset":"pluck"},"sends":{"tr":0.5},
  "clips":[{"id":"c1","start":0,"len":8,"off":0,"name":"A","notes":[{"p":57,"s":0,"l":0.4,"v":0.9},{"p":60,"s":0.5,"l":0.4,"v":0.7},{"p":64,"s":1,"l":0.5,"v":0.8},{"p":59,"s":4,"l":0.5,"v":0.8}]}],
  "fx":[{"id":"e1","type":"ech","on":true,"p":{"rep":50,"beat":0.75}}]},
 {"id":"tr","name":"Space","kind":"return","color":"#4cc9f0","vol":0.8,"pan":0,"clips":[],"sends":{},"fx":[{"id":"e2","type":"ech","on":true,"p":{"feed":"ends"}}]}
 ]})";

Value sceneFx(const Value& song, const std::string& id) {
  const Value sc = fm::scene::Builder(song, {}).build(), N = sc.get("nodes");
  for (size_t n = 0; n < N.size(); ++n) {
    const Value F = N.at(n).get("fx");
    for (size_t i = 0; i < F.size(); ++i) if (F.at(i).get("id").str() == id) return F.at(i);
  }
  return Value();
}
// what stands in the scene's line at a beat
int bitsAt(const Value& ev, double beat) {
  int m = 0;
  for (size_t i = 0; i + 1 < ev.size(); i += 2) if (ev.at(i).num() <= beat + 1e-6) m = (int)ev.at(i + 1).num();
  return m;
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = ".";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[i + 1];
  fs::remove_all(out + "/state");
  fs::create_directories(out + "/state");
  const std::string file = out + "/echo.421";
  {
    std::string err;
    song::Song seed;
    Value v;
    fm::json::read(kSong, v, err);
    check(seed.openValue(v, "Echo") && seed.save(file, err), "the test song saves " + err);
  }

  TestHost host;
  host.dir = out + "/state";
  const int W = 2600, H = 900;
  auto app = std::make_unique<AppCore>(host, 0, false);
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
  double now = 0;
  auto settle = [&](double s = 0.25) {
    for (double t = 0; t < s; t += 1 / 60.0) {
      now += 1 / 60.0;
      if (!app->needsFrame(now)) continue;
      app->draw(surf->getCanvas(), W, H, 1, now);
      app->frameDone({2.0, -1, 1000 / 60.0});
    }
  };
  auto shot = [&](const std::string& name) {
    app->draw(surf->getCanvas(), W, H, 1, now, true);
    SkPixmap pm;
    SkFILEWStream f((out + "/" + name + ".png").c_str());
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  };
  settle();
  check(app->openSong(file), "the app opens the song");
  app->showArrangement(true);
  app->showDevices(true);
  app->devicesDock()->setBrowserAt(dev::BrowserAt::Window);
  app->arrangement()->selectTrack(0);
  settle(0.5);
  song::Song* S = app->arrangement()->song();
  auto panel = [&](const std::string& id = "e1") { return app->devicesDock()->chain()->panel(id); };
  auto P = [&](const char* k) { return S->value().get("tracks").at(0).get("fx").at(0).get("p").get(k); };
  auto notes = [&](size_t i) { return S->value().get("tracks").at(0).get("clips").at(0).get("notes").at(i).get("th"); };
  auto ev = [&](const std::string& id = "e1") { return sceneFx(S->value(), id).get("p").get("ev"); };
  auto down = [&](SkPoint p) { app->pointer({PointerEvent::Move, p.x(), p.y()}); app->pointer({PointerEvent::Down, p.x(), p.y(), 0, 1, 0}); };
  auto up = [&](SkPoint p) { app->pointer({PointerEvent::Up, p.x(), p.y(), 0, 1, 0}); settle(); app->devicesDock()->flush(); settle(); };
  auto click = [&](SkPoint p) { down(p); up(p); };
  auto find = [&](const std::string& label) {
    std::function<ui::View*(ui::View*)> go = [&](ui::View* v) -> ui::View* {
      if (v->hidden()) return nullptr;
      if (v->describe() == label) return v;
      for (auto& k : v->children()) if (ui::View* r = go(k.get())) return r;
      return nullptr;
    };
    return go(panel());
  };
  if (!panel()) { check(false, "the Echo stands under the song"); return 1; }

  // ---- what the engine is told
  check((bitsAt(ev(), .1) & 1) && (bitsAt(ev(), 4.2) & 1), "All: every note goes into the echo");
  check((bitsAt(ev(), 0.1) & 2) && (bitsAt(ev(), .6) & 2) && !(bitsAt(ev(), 4.2) & 2), "A and C are not in G: their echoes step back there; the B's stay");
  check(!(bitsAt(ev("e2"), .1) & 1) && !(bitsAt(ev("e2"), .6) & 1) && (bitsAt(ev("e2"), 1.1) & 1) && (bitsAt(ev("e2"), 4.2) & 1), "Ends, on a return: only the E and the B of the track that sends to it");

  // ---- the picture
  const dev::EchoSong* e = dev::echoSong("e1");
  check(e && e->chips.size() == 4 && e->chips[2].last && e->chips[3].last && !e->chips[0].last && e->chips[0].off, "its picture knows the four notes, the ends and the chords");
  check(e && e->chords.size() >= 2 && e->chords[0].name == "Am" && e->chords[1].name == "G", "and the chords by name");
  shot("echo");
  const SkRect pic = panel()->picture()->winRect();
  auto at = [&](double beat, float y) { return SkPoint{pic.left() + (float)(beat / 8) * pic.width(), pic.top() + y}; };
  {
    const size_t u0 = S->history().undoSteps().size();
    const SkPoint a = at(5, 70);  // the first row
    down(a);
    for (int i = 1; i <= 10; ++i) app->pointer({PointerEvent::Move, a.x() + pic.width() / 8 * .25f * (float)i / 10, a.y(), 0, 1, 0});
    up({a.x() + pic.width() / 8 * .25f, a.y()});
    check(std::fabs(P("beat").num() - 1) < 1e-6, "a row dragged a sixteenth to the right: 1/4 (" + std::to_string(P("beat").num()) + ")");
    check(P("rep").num() == 50 && S->history().undoSteps().size() == u0 + 1, "the repeats stay, one undo step");
    down(a);
    for (int i = 1; i <= 10; ++i) app->pointer({PointerEvent::Move, a.x(), a.y() - 4.f * (float)i, 0, 1, 0});
    up({a.x(), a.y() - 40});
    check(P("rep").num() > 60 && std::fabs(P("beat").num() - 1) < 1e-6, "dragged up: more repeats (" + std::to_string(P("rep").num()) + ")");
  }
  click(at(.2, 11));
  check(P("feed").str() == "own" && !notes(0).isNum() && notes(1).isNum() && notes(2).isNum() && notes(3).isNum(), "a click on the first note: it no longer echoes, the others do");
  check(!(bitsAt(ev(), .1) & 1) && (bitsAt(ev(), .6) & 1), "and the engine hears of it");
  click(at(.2, 11));
  check((bitsAt(ev(), .1) & 1), "another click: it echoes again");
  app->arrangement()->undo();
  app->arrangement()->undo();
  settle();
  check(P("feed").str() != "own" && !notes(1).isNum(), "two undo steps put it back");

  // ---- its buttons
  auto press = [&](const char* strip, int i) {
    auto* s = static_cast<dev::EchoStrip*>(find(strip));
    if (!s) { check(false, std::string(strip) + " is there"); return; }
    const SkRect w = s->winRect(), c = s->cell(i);
    click({w.left() + c.centerX(), w.top() + c.centerY()});
  };
  auto lit = [&](const char* strip) { auto* s = static_cast<dev::EchoStrip*>(find(strip)); return s ? s->on() : -2; };
  press("Start with", 4);
  check(P("mach").str() == "Oil" && P("feed").str() == "ends" && P("rep").num() == 80 && lit("Start with") == 4 && lit("Character") == 5 && lit("Rhythm") == 1, "Dub: oil, only phrase ends, eighty; its buttons are lit");
  shot("dub");
  press("Rhythm", 3);
  check(P("beat").num() == .5 && P("swing").num() == 60 && lit("Rhythm") == 3 && lit("Start with") == -1, "Gallop: eighths with swing");
  press("Character", 1);
  check(lit("Character") == 1 && lit("Rhythm") == 3, "Reel");
  press("Start with", 1);

  // ---- Throw, held while the song plays from 0.45 to 0.8: the C
  {
    ui::View* b = find("Throw");
    check(b != nullptr, "the Throw button is there");
    if (b) {
      const SkRect r = b->winRect();
      const SkPoint p{r.centerX(), r.centerY()};
      down(p);
      check(song::gEchoHeld == "e1", "held: the engine opens the way in");
      for (double q = .45; q <= .8; q += .05) panel()->setBeat(q);
      check(dev::echoSong("e1")->chips[1].own && !dev::echoSong("e1")->chips[0].own, "the note that plays lights up");
      up(p);
      check(song::gEchoHeld.empty() && P("feed").str() == "own" && P("hold").isNull(), "let go: Picked, and nothing of the button stays in the song");
      check(notes(1).isNum() && !notes(0).isNum() && !notes(2).isNum() && !notes(3).isNum(), "only the C was thrown");
      shot("thrown");
    }
  }
  press("Start with", 1);

  // ---- the lamps
  {
    auto* L = panel()->echoLamps();
    check(L != nullptr, "the lamps are there");
    if (L) {
      auto fix = [&](int i) { const SkRect w = L->winRect(), c = L->cell(i); click({w.left() + c.centerX(), w.top() + c.centerY()}); };
      panel()->echoTold({.2f, .5f, .4f, .4f, .4f, 0});
      const double low = panel()->state().get(panel()->def(), "lowc");
      fix(0);
      check(panel()->state().get(panel()->def(), "lowc") == low, "a lamp that is dark does nothing");
      panel()->echoTold({.2f, .5f, 1.5f, 1.4f, 1.3f, 0});
      settle();
      shot("lamps");
      check(L->lit(0) && L->lit(1) && L->lit(2), "all three warn");
      fix(0);
      check(P("lowc").num() > low && P("lowc").num() <= 400, "Mud: a higher Low cut (" + std::to_string(P("lowc").num()) + ")");
      const double room = panel()->state().get(panel()->def(), "room"), width = panel()->state().get(panel()->def(), "width");
      L = panel()->echoLamps();
      fix(1);
      check(P("room").num() > room, "Crowded: more room (" + std::to_string(P("room").num()) + ")");
      L = panel()->echoLamps();
      fix(2);
      check(P("width").num() < width, "Mono: less width (" + std::to_string(P("width").num()) + ")");
    }
  }

  // ---- one device with the other four echoes
  {
    const dev::DeviceFamily* f = dev::familyOfType("ech", false);
    check(f && f == dev::familyOfType("delay", false) && f == dev::familyOfType("etape", false) && f->modes[0].type == "ech", "the four echoes and this one are one device");
    const dev::DeviceDef* d = dev::Catalog::get().fx("delay");
    dev::DeviceState s = dev::stateOf(dev::newFx(*d, "x"), false);
    s.s["sync"] = "1/8 dotted";
    s.v["feedback"] = 62;
    const Value old = dev::fxValue(dev::newFx(*d, "x"), s), as = dev::inMode(old, *f, 0, Value());
    check(as.get("type").str() == "ech" && std::fabs(as.get("p").get("beat").num() - .75) < 1e-6 && as.get("p").get("rep").num() == 62, "from Clean: the same time and repeats");
    check(dev::stateOf(dev::inMode(as, *f, 1, old), false).same(s), "and back it is what it was");
    dev::DeviceState t = dev::stateOf(as, false);
    t.v["beat"] = 1;
    const Value back = dev::inMode(dev::fxValue(as, t), *f, 1, old);
    check(back.get("p").get("sync").str() == "free" && back.get("p").get("time").num() > .1, "a time turned here goes along");
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
