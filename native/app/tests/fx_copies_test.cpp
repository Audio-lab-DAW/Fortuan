// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Copies of effects that still turn (docs/native-ui/changeable-copies.md) in the whole app with 421Thalamus' own sound: a learned
// copy of an echo, a drive and an EQ against the real ones, before and after a dial is turned; one that moves is refused and recorded
// instead; saving, unfreezing, the way back. --only TYPE: one effect, --dial KEY: the dial to keep, --any: whatever comes of it, with numbers.
// --plug NAME [--folder DIR]: an installed plug-in effect instead, both kinds, with numbers.
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>

#include "../instruments/pcopy_map.h"
#include "arrange/arrange.h"
#include "cmds/track_menu.h"
#include "copies/copies.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "devices/copy_def.h"
#include "devices/dock.h"
#include "devices/inst_pics.h"
#include "devices/panel.h"
#include "devices/plug_face.h"
#include "devices/song_link.h"
#include "files/audio.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "rest/rest_util.h"
#include "song/engine.h"
#include "song/knobs.h"
#include "song/song.h"

namespace fs = std::filesystem;
using namespace fn;
using fm::Value;

namespace {
int gFails = 0, gChecks = 0;
double gRate = 48000;  // --rate: what is heard and compared; copies are always learned at 48 kHz
std::string gTheme;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
std::string n1(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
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
      if (app->arrangement()) app->arrangement()->engine().poll();  // this program has no loop of its own that does
#ifdef __APPLE__
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, .004, false);  // the engine does some of its work, and a plug-in most of it, on this thread
#else
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
#endif
    }
    settle(.2);
    return true;
  }
};


std::string songText(const std::string& fx) {
  return "{\"bpm\":120,\"master\":0.8,\"mfx\":[],\"tracks\":[{\"id\":\"tb\",\"name\":\"Bass\",\"kind\":\"inst\",\"color\":\"#7a8bff\",\"vol\":0.8,\"pan\":0,\"inst\":{\"preset\":\"wtab\",\"cut\":3000,\"a\":0.005,\"r\":0.2},"
         "\"sends\":{},\"lanes\":[],\"fx\":[{\"id\":\"g1\",\"type\":\"util\",\"on\":true,\"p\":{\"gain\":-3}}," + fx + ",{\"id\":\"g2\",\"type\":\"util\",\"on\":true,\"p\":{\"gain\":1}}],\"clips\":[{\"id\":\"cb\",\"name\":\"Bass\",\"start\":0,\"len\":8,\"off\":0,\"notes\":["
         "{\"s\":0,\"l\":1.5,\"p\":36,\"v\":0.8},{\"s\":2,\"l\":0.5,\"p\":43,\"v\":0.6},{\"s\":3,\"l\":0.25,\"p\":60,\"v\":0.6},{\"s\":4,\"l\":3,\"p\":36,\"v\":0.8}]}]}]}";
}
files::Pcm heard(App& a) {
  song::Engine::BounceJob j;
  const std::string out = a.out + "/heard.wav";
  song::Song& S = *a.song();
  j.scene = S.trackRenderScene(0, song::Song::Render::Post, false, gRate);
  j.rate = gRate;
  j.autoList = cmds::recordingAuto(S, 0, true);
  j.to = 8; j.tail = 2; j.out = out; j.seed = 1;
  bool done = false, good = false; std::string why;
  a.app->arrangement()->engine().bounce(j, a.out, [&](bool ok, std::string r) { done = true; good = ok; why = r; });
  a.until([&] { return done; });
  files::Pcm p;
  if (!good || !files::readAudio(out, p, why)) check(false, "the track can be heard " + why);
  if (p.R.empty()) p.R = p.L;
  return p;
}
double apart(const files::Pcm& a, const files::Pcm& b) {  // the difference, dB under the first
  double d = 0, e = 0;
  for (size_t i = 0; i < std::min(a.L.size(), b.L.size()); ++i) { const double x = a.L[i] - b.L[i], y = a.R[i] - b.R[i]; d += x * x + y * y; e += (double)a.L[i] * a.L[i] + (double)a.R[i] * a.R[i]; }
  return 10 * std::log10((d + 1e-12) / (e + 1e-12));
}
void dial(App& a, const std::string& key, double v) {
  a.song()->editTracks({0}, "Dial", [&](Value& t) {
    std::vector<Value> F;
    for (size_t i = 0; i < t.get("fx").size(); ++i) { Value f = t.get("fx").at(i); if (f.get("id").str() == "e") f = fm::objWith(f, fm::key("p"), fm::objWith(f.get("p"), fm::key(key), Value::num(v))); F.push_back(f); }
    t = fm::objWith(t, fm::key("fx"), fm::makeArr(std::move(F)));
  });
  a.app->arrangement()->edited(true);
  a.settle(.2);
}
std::string openWith(App& a, const std::string& fx) {
  song::Song s; Value v; std::string err;
  static int no = 0;  // a song that is open already is not opened again
  const std::string file = a.out + "/fx" + std::to_string(++no) + ".421";
  if (!fm::json::read(songText(fx), v, err) || !s.openValue(v, "Fx") || !s.save(file, err) || !a.app->openSong(file)) return "no song " + err;
  a.app->showArrangement(true); a.app->showDevices(true); a.settle(.4);
  return "";
}
std::string make(App& a, const copies::FxPlan& p, double* off = nullptr) {
  std::string why = "?"; bool done = false;
  const auto t0 = std::chrono::steady_clock::now();
  auto w = copies::make(*a.app, p, [&](std::string s) { why = s; done = true; });
  a.until([&] { return done; }, 400);
  if (off) *off = copies::offOf(*w);
  std::printf("     %s: %.1f s, %s, off %.1f dB\n", p.name.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), why.empty() ? "made" : why.c_str(), copies::offOf(*w));
  return why;
}
#ifdef FN_ENGINE
// --plug NAME [--folder DIR]: an installed plug-in effect, learned and as versions of the track, its first dial (or --dial LABEL) kept
void plugFxCarry(App& a, const plug::Found& f);
void plugFx(App& a, const std::string& name, const std::string& folder, const std::string& label) {
  plug::PluginHost& H = a.app->plugins();
  plug::Found f;
  bool done = false;
  H.scan([&](const std::string&) { done = true; }, folder.empty() ? std::vector<std::string>{} : std::vector<std::string>{folder});
  a.until([&] { return done && !H.scanning(); }, 600);
  for (const plug::Found& x : H.list().plugins) if (!x.inst && x.name.find(name) != std::string::npos && f.name.empty()) f = x;
  check(!f.name.empty(), name + " is installed");
  if (f.name.empty()) { for (const plug::Found& x : H.list().plugins) if (!x.inst) std::printf("     %s\n", x.name.c_str()); return; }
  if (std::getenv("COPY_CARRY")) { plugFxCarry(a, f); return; }
  for (const bool takes : {false, true}) {
    const std::string key = takes ? "kfx2" : "kfx1";
    fm::ObjBuilder p, e;
    p.set(fm::key("name"), Value::str(f.name)); p.set(fm::key("key"), Value::str(key)); p.set(fm::key("path"), Value::str(f.path)); p.set(fm::key("uid"), Value::str(f.uid));
    e.set(fm::key("id"), Value::str("e")); e.set(fm::key("type"), Value::str("vst3")); e.set(fm::key("on"), Value::boolean(true)); e.set(fm::key("p"), p.build());
    check(openWith(a, fm::json::toText(e.build())).empty(), f.name + (takes ? ", versions of the track" : ", learned"));
    song::Song& S = *a.song();
    if (dev::plugWanted) dev::plugWanted(key);
    check(a.until([&] { const dev::PlugFace* q = dev::plugFace(key); return q && q->def && !q->v.empty() && !a.app->arrangement()->engine().loading(); }, 120), "it loads and tells its dials");
    a.settle(.5);
    const auto all = copies::fxDialsOf(S, 0, "e");
    std::printf("     it has:");
    for (auto& d : all) std::printf(" %s (%.2f) |", d.d.label.c_str(), d.d.def);
    std::printf("\n");
    copies::FxPlan pl = copies::fxPlanFor(S, 0, "e");
    if (!label.empty()) { pl.dials.clear(); for (auto& d : all) if (d.d.label == label) pl.dials = {d}; }
    check(pl.dials.size() == 1, "one dial is kept");
    if (pl.dials.size() != 1) return;
    pl.takes = takes;
    pl.anyway = true;
    const copies::Dial d = pl.dials[0];
    heard(a);
    const files::Pcm real = heard(a);
    const double twice = apart(real, heard(a));
    if (make(a, pl) != "") { check(false, "a copy is made"); continue; }
    check(S.isFxCopy(0, "e"), "the copy stands there");
    std::printf("     the plug-in twice: %.1f dB, the copy: %.1f dB\n", twice, apart(real, heard(a)));
    a.png(std::string("plug-") + (takes ? "takes.png" : "learned.png"));
    const double x = d.place(d.d.def) < .5 ? .75 : .25;
    dial(a, d.d.k, d.value(x));
    const files::Pcm copied = heard(a);
    check(takes ? cmds::unfreezeTracks(*a.app, {0}) : copies::realFxBack(*a.app, 0, "e"), "the plug-in comes back");
    a.until([&] { const dev::PlugFace* q = dev::plugFace(key); return q && q->v.count(d.d.k) && std::fabs(q->v.at(d.d.k) - x) < .01; }, 20);
    const dev::PlugFace* q = dev::plugFace(key);
    check(q && q->v.count(d.d.k) && std::fabs(q->v.at(d.d.k) - x) < .01, "with " + d.d.label + " as it was left on the copy");
    heard(a);
    const files::Pcm turned = heard(a);
    std::printf("     turned to a step: %.1f dB (without turning %.1f)\n", apart(turned, copied), apart(turned, real));
  }
}
// the copy that rests beside a plug-in effect: it goes along with the song, plays where the plug-in is missing, makes room when it is back
void plugFxCarry(App& a, const plug::Found& f) {
  fm::ObjBuilder p, e;
  p.set(fm::key("name"), Value::str(f.name)); p.set(fm::key("key"), Value::str("kfx3")); p.set(fm::key("path"), Value::str(f.path)); p.set(fm::key("uid"), Value::str(f.uid));
  e.set(fm::key("id"), Value::str("e")); e.set(fm::key("type"), Value::str("vst3")); e.set(fm::key("on"), Value::boolean(true)); e.set(fm::key("p"), p.build());
  check(openWith(a, fm::json::toText(e.build())).empty(), f.name + ", for where it is missing");
  if (dev::plugWanted) dev::plugWanted("kfx3");
  check(a.until([&] { const dev::PlugFace* q = dev::plugFace("kfx3"); return q && q->def && !q->v.empty() && !a.app->arrangement()->engine().loading(); }, 60), "it loads and tells its dials");
  a.settle(.5);
  song::Song& S = *a.song();
  heard(a);
  const files::Pcm real = heard(a);
  const auto dials = copies::fxPlanFor(S, 0, "e").dials;
  copies::openAll(*a.app);
  a.settle(.5);
  a.png("carry.png");
  check(a.pick("Record copy") && a.until([&] { return copies::busy(); }, 20) && a.until([&] { return !copies::busy(); }, 300), "its copy is learned in the window");
  a.settle(.5);
  a.png("carried.png");
  check(S.hasFxSpare(0, "e") && !S.isFxCopy(0, "e") && !S.fxSpareOld(0, "e"), "it rests beside the plug-in, which plays on");
  if (!S.hasFxSpare(0, "e") || dials.empty()) return;
  heard(a);
  check(apart(real, heard(a)) < -60, "with its sound as before");
  const std::string k = dials[0].d.k;
  dev::turnPlug("kfx3", k, .5);
  a.settle(.5);
  std::string err, now;
  a.app->plugins().state("kfx3", [&](std::string st) { now = std::move(st); });
  a.until([&] { return !now.empty(); });
  S.setPlugState("kfx3", now, true);
  copies::follow(*a.app);
  check(!S.fxSpareOld(0, "e"), "a kept dial that is turned leaves the copy good");
  heard(a);
  const files::Pcm half = heard(a);
  check(S.save(a.out + "/carry.421", err), "the song saves " + err);
  const auto place = song::Song::plugPlace;
  song::Song::plugPlace = [](const std::string&, const std::string&, const std::string&) { song::PlugPlace x; x.here = false; return x; };  // a computer without it
  fs::copy_file(a.out + "/carry.421", a.out + "/away.421", fs::copy_options::overwrite_existing);
  check(a.app->openSong(a.out + "/away.421") && a.until([&] { return a.song()->isFxCopy(0, "e"); }, 20), "where it is missing, the copy plays by itself");
  song::Song& O = *a.song();
  if (!O.isFxCopy(0, "e")) return;
  check(std::fabs(O.trackValue(0).get("fx").at(1).get("p").get(k).num() - 50) < .1, "with the dial as it was left");
  std::printf("     it lies %.1f dB under the plug-in there\n", apart(half, heard(a)));
  a.png("missing.png");
  dial(a, k, 25);
  check(O.save("", err), "it is saved there " + err);
  song::Song::plugPlace = place;
  fs::copy_file(a.out + "/away.421", a.out + "/home.421", fs::copy_options::overwrite_existing);
  check(a.app->openSong(a.out + "/home.421") && a.until([&] { return !a.song()->isFxCopy(0, "e"); }, 20), "back where the plug-in is, it takes over");
  const bool turned = a.until([&] { const dev::PlugFace* q = dev::plugFace("kfx3"); return q && q->v.count(k) && std::fabs(q->v.at(k) - .25) < .01; }, 30);
  check(turned && a.song()->hasFxSpare(0, "e"), "with the dial as it was turned there, the copy beside it again");
  bool went = false, gone = false;
  copies::leave(*a.app, [&](bool go) { gone = true; went = go; });
  a.settle(.4);
  a.png("leave.png");
  check(!gone && a.pick("Without copies") && gone && went && !a.song()->hasFxSpare(0, "e"), "before the song goes to somebody else it asks, and takes the copy out");
}
#endif
}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::string out = "fx-copies-out", only, dialKey, plugIn, folder, err;
  bool any = false;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--out" && i + 1 < argc) out = argv[++i];
    else if (std::string(argv[i]) == "--only" && i + 1 < argc) only = argv[++i];
    else if (std::string(argv[i]) == "--any") any = true;
    else if (std::string(argv[i]) == "--rate" && i + 1 < argc) gRate = std::atof(argv[++i]);
    else if (std::string(argv[i]) == "--plug" && i + 1 < argc) plugIn = argv[++i];
    else if (std::string(argv[i]) == "--folder" && i + 1 < argc) folder = argv[++i];
    else if (std::string(argv[i]) == "--dial" && i + 1 < argc) dialKey = argv[++i];
  }
#ifdef FN_ENGINE
  { int code = 0; if (song::pluginScannerChild(argc, argv, code)) return code; }
  song::useThalamus(argv[0]);
#endif
  fs::create_directories(out);
  out = fs::absolute(out).string();
  fs::remove_all(out + "/state");
  fs::create_directories(out + "/state");
  { song::Song s; Value v; check(fm::json::read(songText("{\"id\":\"e\",\"type\":\"util\",\"on\":true,\"p\":{}}"), v, err) && s.openValue(v, "Fx") && s.save(out + "/fx.421", err), "the test song saves " + err); }
  App a(out, out + "/fx.421");
  struct Case { std::string type, p, key; double to, same, turned; };  // how close at least: as it stands, and with the dial between two steps
  std::vector<Case> cases = {{"drive", "{\"drive\":10}", "drive", 42, -14, -11}, {"reverb", "{\"mix\":35}", "mix", 60, -30, -20}, {"filter", "{}", "", 0, -40, 0}};
  if (const auto it = std::find_if(cases.begin(), cases.end(), [&](const Case& c) { return c.type == only && dialKey.empty() && !any; }); it != cases.end()) cases = {Case(*it)};
  else if (!only.empty() && only != "none") cases = {{only, "{}", dialKey, 60, 0, 0}};
  if (only == "none") cases.clear();  // only the one that moves
#ifdef FN_ENGINE
  if (!plugIn.empty()) { plugFx(a, plugIn, folder, dialKey); cases.clear(); only = "-"; }
  for (const Case& c : cases) {
    check(openWith(a, "{\"id\":\"e\",\"type\":\"" + c.type + "\",\"on\":true,\"p\":" + c.p + "}").empty(), c.type + " opens");
    song::Song& S = *a.song();
    std::string why;
    if (!copies::canCopyFx(S, 0, "e", &why)) { check(any, "it can be copied: " + why); continue; }
    copies::FxPlan p = copies::fxPlanFor(S, 0, "e");
    if (!c.key.empty()) { p.dials.clear(); for (const copies::Dial& d : copies::fxDialsOf(S, 0, "e")) if (d.d.k == c.key) p.dials = {d}; check(p.dials.size() == 1, "its dial is there"); }
    else if (!any) p.dials.clear();
    p.anyway = any;
    const files::Pcm real = heard(a);
    const std::string was = fm::json::toText(S.trackValue(0));
    if (make(a, p) != "") { check(any, "a copy is made"); continue; }
    check(S.isFxCopy(0, "e") && S.tracks[0].fx.size() == 3, "it stands where the effect stood");
    const double same = apart(real, heard(a));
    check(any || same < c.same, c.type + ": the copy lies " + n1(same) + " dB under the effect");
    a.png("copy-" + c.type + ".png");
    check(S.save(out + "/again.421", err), "it saves");
    std::printf("     the song file is %.2f MB\n", (double)fs::file_size(out + "/again.421") / 1e6);
    if (!c.key.empty()) {
      dial(a, c.key, c.to);
      const files::Pcm copied = heard(a);
      check(copies::realFxBack(*a.app, 0, "e") && !S.isFxCopy(0, "e"), "the real one comes back");
      const Value f = S.trackValue(0).get("fx").at(1);
      check(f.get("type").str() == c.type && f.get("p").get(c.key).num() == c.to && !f.find("orig"), "with its dial as it was left on the copy");
      const files::Pcm turned = heard(a);
      const double off = apart(turned, copied);
      check(off < c.turned && apart(turned, real) > off + 3, "turned to a place that was not measured it lies " + n1(off) + " dB under (without turning " + n1(apart(turned, real)) + ")");
      for (int i = 0; i < 3; ++i) a.keyZ();
      check(fm::json::toText(S.trackValue(0)) == was, "undo takes all of it back");
    }
  }
  if (only.empty() || only == "none") {  // one that moves
    check(openWith(a, "{\"id\":\"e\",\"type\":\"chorus\",\"on\":true,\"p\":{}},{\"id\":\"e2\",\"type\":\"filter\",\"on\":true,\"p\":{}}").empty(), "chorus opens");
    song::Song& S = *a.song();
    copies::FxPlan p = copies::fxPlanFor(S, 0, "e");
    const std::string was = fm::json::toText(S.trackValue(0));
    check(make(a, p).rfind("rough", 0) == 0 && fm::json::toText(S.trackValue(0)) == was, "a learned copy of it is refused, nothing changes");
    p.takes = true;
    std::string why;
    check(copies::canTakeFx(S, 0, "e", &why) && p.dials.size() == 1, "versions of the track can be made " + why);
    const files::Pcm real = heard(a);
    check(make(a, p) == "" && S.tracks[0].frozen && S.isFxCopy(0, "e") && S.tracks[0].fx.size() == 3, "the track is frozen, the copy stands before what stays live");
    const double same = apart(real, heard(a));
    check(same < -60, "it is the same sound: " + n1(same) + " dB under");
    const copies::Dial& d = p.dials[0];
    dial(a, d.d.k, d.value(.25));  // a step
    const files::Pcm copied = heard(a);
    check(cmds::unfreezeTracks(*a.app, {0}) && !S.tracks[0].frozen && !S.isFxCopy(0, "e"), "Unfreeze brings the effect back");
    check(std::fabs(S.trackValue(0).get("fx").at(1).get("p").get(d.d.k).num() - d.value(.25)) < 1e-6 && S.trackValue(0).get("fx").size() == 4, "with " + d.d.label + " where the copy had it");
    const files::Pcm turned = heard(a);
    check(apart(turned, copied) < -60 && apart(turned, real) > -40, "at a recorded step it was exact: " + n1(apart(turned, copied)) + " dB under (without turning " + n1(apart(turned, real)) + ")");
    // the window
    copies::openFx(*a.app, 0, "e");
    a.settle(.5);
    a.png("window.png");
    check(rest::findSheet("keep-effect") != nullptr && a.pick("Versions of track"), "the window offers both kinds");
    a.settle(.3);
    a.png("window-takes.png");
  }
#else
  check(copies::canCopyFx(*a.song(), 0, "e"), "an effect can be copied");
#endif
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  std::fflush(stdout);
  std::_Exit(gFails ? 1 : 0);
}
