// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Limiter in the whole app (28 Dec 2026): its picture shows the song, a click on Learn, Fix, a section, Copy, On / Off, the end
// of a section and the white line does what it says, and Match and Dry are only heard. --engine: with 421Thalamus' own sound.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/menu_icons.h"
#include "core/ui/widgets.h"
#include "devices/dock.h"
#include "devices/limiter_song.h"
#include "devices/listen_keys.h"
#include "devices/panel.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "song/engine.h"
#include "song/limiter_sections.h"
#include "song/song.h"

namespace fs = std::filesystem;
using namespace fn;
using fm::Value;
namespace lims = dev::lims;

namespace {
int gFails = 0, gChecks = 0;
bool gEngine = false;
std::string gTheme;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
std::string n2(double v) { char b[32]; std::snprintf(b, sizeof b, "%.2f", v); return b; }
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
};

struct App {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  std::string out;
  double now = 0;
  const int W, H = 940;
  App(const std::string& o, const std::string& file, int width = 1500) : out(o), W(width) {
    host.dir = o + "/state";
    app = std::make_unique<AppCore>(host, 0, false);
    if (!gTheme.empty()) app->frame().prefs.set("look.theme", frame::Json(gTheme));
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W * 2, H * 2, SkColorSpace::MakeSRGB()));
    settle(0.2);
    check(app->openSong(file), "the app opens the song");
    app->showArrangement(true);
    app->showDevices(true);
    settle(0.4);
  }
  void frame() {
    now += 1 / 60.0;
    if (!app->needsFrame(now)) return;
    ++frames;
    app->draw(surf->getCanvas(), W * 2, H * 2, 2, now);
    app->frameDone({2.0, -1, 1000 / 60.0});
  }
  long frames = 0;
  void settle(double s = 0.3) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  void png(const std::string& n) {
    SkPixmap pm;
    SkFILEWStream f((out + "/" + n).c_str());
    if (surf->peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
  }
  song::Song* song() { return app->arrangement()->song(); }
  dev::DevicesDock* dock() { return app->devicesDock(); }
  void click(SkPoint p, int button = 0, int times = 1) {
    app->pointer({PointerEvent::Move, p.x(), p.y()});
    for (int k = 1; k <= times; ++k) {
      app->pointer({PointerEvent::Down, p.x(), p.y(), button, k, 0});
      app->pointer({PointerEvent::Up, p.x(), p.y(), button, k, 0});
    }
    settle(0.25);
  }
  // a menu entry or button in the open layers (menus, dialogs), newest layer first
  ui::View* find(const std::string& label) {
    std::function<ui::View*(ui::View*)> go = [&](ui::View* v) -> ui::View* {
      if (v->hidden()) return nullptr;
      if (v->describe() == label) return v;
      for (auto& k : v->children()) if (ui::View* r = go(k.get())) return r;
      return nullptr;
    };
    auto L = app->ui().layers();
    for (size_t i = L.size(); i-- > 0;) if (ui::View* r = go(L[i])) return r;
    return nullptr;
  }
  bool pick(const std::string& label) {  // with the mouse
    ui::View* v = find(label);
    if (!v) { std::printf("     no \"%s\" open\n", label.c_str()); return false; }
    SkRect r = v->winRect();
    click({r.centerX(), r.centerY()});
    return true;
  }
  dev::DevicePanel* P() { return dock()->limiterPanel("lim"); }
  // a place in the Limiter's picture, in its own points
  SkPoint at(float x, float y) {
    const SkRect w = P()->picture()->winRect();
    const float k = w.width() / P()->picture()->bounds().width();
    return {w.left() + x * k, w.top() + y * k};
  }
  void tap(float x, float y) { click(at(x, y)); }
  void drag(SkPoint a, SkPoint b, const std::function<void()>& midway = {}) {
    app->pointer({PointerEvent::Move, a.x(), a.y()});
    app->pointer({PointerEvent::Down, a.x(), a.y(), 0, 1, 0});
    for (int i = 1; i <= 8; ++i) { app->pointer({PointerEvent::Move, a.x() + (b.x() - a.x()) * (float)i / 8, a.y() + (b.y() - a.y()) * (float)i / 8, 0, 1, 0}); frame(); }
    if (midway) midway();
    app->pointer({PointerEvent::Up, b.x(), b.y(), 0, 1, 0});
    settle(.5);
  }
  void keyZ() { KeyEvent e; e.key = Key::Z; e.down = true; e.mods = kPrimary; app->key(e); settle(.3); }
  bool until(const std::function<bool()>& ok, double most = 40) {  // work on other threads: real time
    const auto t0 = std::chrono::steady_clock::now();
    while (!ok()) {
      if (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > most) return false;
      frame();
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    settle(.2);
    return true;
  }
  Value fx() { return song()->value().get("mfx").at(0); }
  Value of(const char* sec) { return song::limiterSection(fx(), sec).get("p"); }
};

// four sections of 8 beats: pads alone, then drums and bass, twice; the last ones louder
std::string songText() {
  std::string drums, bass, pad;
  auto note = [](std::string& o, double s, double l, int p, double v) { o += (o.empty() ? "" : ",") + ("{\"s\":" + n2(s) + ",\"l\":" + n2(l) + ",\"p\":" + std::to_string(p) + ",\"v\":" + n2(v) + "}"); };
  for (int part = 0; part < 4; ++part) for (int b = 0; b < 8; ++b) {
    const double at = part * 8 + b;
    if (b % 4 == 0) note(pad, at, 3.9, 60 + b / 4 * 3, .7);
    if (part % 2) { note(drums, at, .5, 36, 1); note(bass, at + .5, .4, 36 + b % 3, part == 3 ? 1 : .6); }
  }
  auto track = [](const char* id, const char* name, const char* preset, const char* vol, const std::string& notes) {
    return std::string("{\"id\":\"") + id + "\",\"name\":\"" + name + "\",\"kind\":\"inst\",\"color\":\"#7a8bff\",\"vol\":" + vol + ",\"pan\":0,\"inst\":{\"preset\":\"" + preset +
           "\"},\"sends\":{},\"lanes\":[],\"fx\":[],\"clips\":[{\"id\":\"c" + id + "\",\"name\":\"" + name + "\",\"start\":0,\"len\":32,\"off\":0,\"notes\":[" + notes + "]}]}";
  };
  return "{\"bpm\":120,\"master\":0.8,\"mfx\":[{\"id\":\"lim\",\"type\":\"mlim\",\"on\":true,\"p\":{\"gain\":0,\"ceil\":-1}}],\"sections\":["
         "{\"id\":\"s1\",\"name\":\"Intro\",\"start\":0,\"len\":8,\"color\":\"#4cc9f0\"},{\"id\":\"s2\",\"name\":\"Drop\",\"start\":8,\"len\":8,\"color\":\"#ff7a7a\"},"
         "{\"id\":\"s3\",\"name\":\"Break\",\"start\":16,\"len\":8,\"color\":\"#8bd450\"},{\"id\":\"s4\",\"name\":\"Drop 2\",\"start\":24,\"len\":8,\"color\":\"#ffb347\"}],\"tracks\":[" +
         track("tp", "Pad", "saw", "0.5", pad) + "," + track("td", "Drums", "kick", "1", drums) + "," + track("tb", "Bass", "saw", "0.8", bass) + "]}";
}
}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::string out = "limiter-app-out", err;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--out" && i + 1 < argc) out = argv[++i];
    else if (std::string(argv[i]) == "--engine") gEngine = true;
  }
#ifdef FN_ENGINE
  if (gEngine) song::useThalamus(argv[0]);
#endif
  fs::create_directories(out);
  out = fs::absolute(out).string();
  fs::remove_all(out + "/state");
  fs::create_directories(out + "/state");
  const std::string file = out + "/limiter.421";
  {
    song::Song s;
    Value v;
    check(fm::json::read(songText(), v, err) && s.openValue(v, "Limiter") && s.save(file, err), "the test song saves " + err);
  }
  App a(out, file);
  a.app->arrangement()->selectMaster();
  a.settle(.5);
  check(a.P() && a.P()->picture() && a.P()->listenKeys(), "the Master shows the Limiter, with Match and Dry in its strip");
  if (!a.P()) return 1;
  lims::Song& L = lims::of("lim");
  const float w = a.P()->picture()->bounds().width(), h = a.P()->picture()->bounds().height();
  auto x = [&](double f) { return 8 + (w - 16) * (float)f; };
  auto gain = [&](const Value& p) { return p.get("gain").num(); };
  const float foot = h - 15;
  check(w >= 470 && L.secs.size() == 4 && L.secs[1].name == "Drop" && std::fabs(L.secs[1].a - .25) < 1e-6 && !L.per, "it knows the song's sections");
  check(!L.in && a.song()->history().undoSteps().empty(), "nothing is rendered or changed by itself");
  a.png("1-new.png");

  // Learn: one setting for the whole song
  a.tap(40, foot);
  check(L.busy, "Learn listens");
  check(a.until([&] { return !L.busy && L.map.ok; }), "and the song is measured");
  const double learned = gain(a.fx().get("p"));
  check(learned > .5, "Learn sets the loudness (+" + n2(learned) + " dB)");
  check(std::fabs(a.P()->state().v.at("gain") - learned) < 1e-6, "the dial shows it");
  check(a.song()->history().undoSteps().size() == 1, "in one step of Undo");
  a.png("2-learned.png");
  // the dial moves: the map follows, without rendering again
  const auto in = L.in;
  const double loud0 = L.map.lufs;
  for (auto& q : a.P()->picture()->handles()) if (q.id == "gain") {
    const SkPoint from = a.at(q.x, q.y);
    a.drag(from, from - SkPoint{0, 14});
    break;
  }
  const double pulled = gain(a.fx().get("p"));
  check(pulled > learned + 1, "the dot in the wall pushes harder (+" + n2(pulled) + " dB)");
  check(a.until([&] { return L.map.ok && L.map.lufs > loud0 + .2; }, 20), "a moment later the map is louder, too (" + n2(L.map.lufs) + " / " + n2(loud0) + ")");
  check(L.in == in && !L.old, "worked out from the same sound");
  // the white line
  {
    const double lufs = L.map.lufs;
    const float mapT = 42, wallB = h - 4 - 24 - 4 - 14 - 2, mapB = mapT + (wallB - mapT) * .52f, y = mapB - (mapB - mapT - 4) * (float)((lufs + 34) / 30);
    a.drag(a.at(x(.6), y), a.at(x(.6), y + 8));
    check(gain(a.fx().get("p")) < pulled - 1, "the white line pulls it down again (+" + n2(gain(a.fx().get("p"))) + " dB)");
  }

  // Per section
  a.tap(w - 60, 15);
  check(song::limiterSectionsOn(a.fx()) && L.per, "Per section switches on");
  const double whole = gain(a.fx().get("p"));
  a.tap(x(.3), 35);
  check(L.sel == "s2", "a click on a section takes it");
  a.dock()->limiterPanel("lim");
  for (auto& q : a.P()->picture()->handles()) if (q.id == "gain") { const SkPoint from = a.at(q.x, q.y); a.drag(from, from - SkPoint{0, 10}); break; }
  const double drop = gain(a.of("s2"));
  check(drop > whole + 1 && gain(a.fx().get("p")) == whole, "its dial is its own (+" + n2(drop) + " dB, the song +" + n2(whole) + " dB)");
  check(!a.of("s3").get("gain").isNum() || gain(a.of("s3")) == whole, "the others stay");
  a.png("3-section.png");
  a.tap(w - 19 - 86 - 3 - 28, 15);
  check(L.copying, "Copy waits for a section");
  a.tap(x(.8), 35);
  check(std::fabs(gain(a.of("s4")) - drop) < 1e-6 && L.sel == "s2", "and gives the settings to the one that is clicked");
  a.tap(w - 19 - 86 - 3 - 28, 15);
  check(!L.copying, "Done ends it");
  a.tap(w - 19 - 86 - 3 - 56 - 3 - 23, 15);
  check(fm::json::toText(song::limiterSection(a.fx(), "s2").get("off")) != "null" && L.secs[1].off, "Off leaves the section alone");
  a.tap(w - 19 - 86 - 3 - 56 - 3 - 23, 15);
  check(!L.secs[1].off, "and On limits it again");
  // the end of a section
  {
    const size_t steps = a.song()->history().undoSteps().size();
    a.drag(a.at(x(.5) - 1, 35), a.at(x(.625), 35));
    const auto& S = a.song()->sections;
    check(std::fabs(S[1].len - 12) < 1e-6 && std::fabs(S[2].start - 20) < 1e-6 && std::fabs(S[2].len - 4) < 1e-6, "the border moves in the song (" + n2(S[1].len) + ", " + n2(S[2].start) + ")");
    check(a.song()->history().undoSteps().size() == steps + 1, "as one step of Undo");
    check(std::fabs(L.secs[2].a - .625) < 1e-6, "and in the picture");
    check(!L.old, "the sound in front of the Limiter is still the same");
  }
  // Learn per section: only the chosen one, then all
  check(a.until([&] { return !L.busy && L.map.ok; }), "measured");
  a.settle(1);
  const double four = gain(a.of("s4"));
  a.tap(40, foot);
  check(a.until([&] { return !L.busy; }), "Learn with a section chosen");
  check(std::fabs(gain(a.of("s2")) - drop) > .05 && gain(a.of("s4")) == four, "sets that one only (+" + n2(gain(a.of("s2"))) + " dB)");
  a.tap(x(.3), 35);
  check(L.sel.empty(), "the same section again: the dials are the whole song's");
  const size_t before = a.song()->history().undoSteps().size();
  a.tap(40, foot);
  check(a.until([&] { return !L.busy; }), "Learn without one");
  check(a.of("s1").get("gain").isNum() && a.of("s3").get("gain").isNum() && std::fabs(gain(a.of("s4")) - four) > .05, "sets all of them (" + n2(gain(a.of("s1"))) + ", " + n2(gain(a.of("s2"))) + ", " + n2(gain(a.of("s3"))) + ", " + n2(gain(a.of("s4"))) + ")");
  check(a.song()->history().undoSteps().size() == before + 1, "in one step of Undo");
  a.until([&] { return L.map.ok; });
  a.settle(1);
  a.until([&] { return song::lim::worst(L.map).v < 1.4; }, 5);
  check(song::lim::worst(L.map).v < 1.4, "the song is clean then (" + n2(song::lim::worst(L.map).v) + ")");
  a.png("4-all.png");

  // Fix
  a.tap(x(.8), 35);
  for (auto& q : a.P()->picture()->handles()) if (q.id == "gain") { const SkPoint from = a.at(q.x, q.y); a.drag(from, a.at(q.x, 0)); break; }
  const double hard = gain(a.of("s4"));
  check(a.until([&] { return song::lim::worst(L.map).v > 1; }, 20), "a section pushed too hard shows (" + n2(song::lim::worst(L.map).v) + ")");
  a.png("5-hard.png");
  const double one = gain(a.of("s1"));
  a.tap(w - 30, foot);
  check(a.until([&] { return !L.busy; }), "Fix works it out");
  check(gain(a.of("s4")) < hard - .5 && gain(a.of("s1")) == one, "and turns down that section alone (" + n2(hard) + " to " + n2(gain(a.of("s4"))) + ")");

  // the song changes in front of the Limiter: it says so and waits
  a.song()->setBpm(125);
  a.app->arrangement()->edited(true);
  a.settle(.3);
  check(L.old && L.in, "a change of the song is told, nothing is rendered");
  // Match and Dry
  {
    dev::ListenKeys* K = a.P()->listenKeys();
    const std::string was = fm::json::toText(a.song()->value());
    const SkRect d = K->dry->winRect(), m = K->match->winRect();
    a.click({d.centerX(), d.centerY()});
    check(a.dock()->ear().dry && a.dock()->ear().tie, "Dry is on, with its =");
    a.png("6-dry.png");
    a.click({d.centerX(), d.centerY()});
    check(!a.dock()->ear().dry, "and off again");
    a.click({m.centerX(), m.centerY()});
    check(a.dock()->ear().match, "Match is on");
    check(fm::json::toText(a.song()->value()) == was, "the song holds nothing of it");
    a.click({m.centerX(), m.centerY()});
  }
  // an algorithm by others belongs to the whole song, a character to the section
  if (L.sel.empty()) a.tap(x(.3), 35);
  {
    const Value f = a.fx(), over = lims::overlay(f);
    auto with = [&](const char* alg) { return lims::apart(f, fm::objWith(over, fm::key("p"), fm::objWith(over.get("p"), fm::key("alg"), Value::str(alg)))); };
    const Value v = with("velvet"), z = with("zita");
    check(v.get("p").get("alg").str() != "velvet" && song::limiterSection(v, L.sel).get("p").get("alg").str() == "velvet", "a character is the section's");
    check(z.get("p").get("alg").str() == "zita" && song::limiterSectionDials(z, "s1").get("alg").str() == "zita", "an algorithm by others is the whole song's");
  }
  // the menu of the colours
  a.tap(30, 15);
  check(a.pick("Health") && lims::look().colours == 2, "the colours are chosen in a menu");
  a.png("7-health.png");
  // saved and opened again
  const std::string sec = fm::json::toText(a.fx().get("sec"));
  check(a.song()->save(out + "/again.421", err), "it saves " + err);
  song::Song c;
  check(c.open(out + "/again.421", err) && fm::json::toText(c.value().get("mfx").at(0).get("sec")) == sec, "and opens with every section's settings");
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
