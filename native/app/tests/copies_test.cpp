// Freeze that keeps dials (docs/native-ui/changeable-copies.md) in the whole app, with 421Thalamus' own sound (--engine): the
// question, the window, the recording, a copy that sounds like the instrument and follows its dials, saving, undo, Unfreeze.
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
#include "devices/dock.h"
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

std::string songText() {
  return "{\"bpm\":120,\"master\":0.8,\"mfx\":[],\"tracks\":[{\"id\":\"tb\",\"name\":\"Bass\",\"kind\":\"inst\",\"color\":\"#7a8bff\",\"vol\":0.8,\"pan\":0,\"inst\":{\"preset\":\"wtab\",\"cut\":3000,\"a\":0.005,\"r\":0.2},"
         "\"sends\":{},\"lanes\":[],\"fx\":[{\"id\":\"g1\",\"type\":\"util\",\"on\":true,\"p\":{\"gain\":0}}],\"clips\":[{\"id\":\"cb\",\"name\":\"Bass\",\"start\":0,\"len\":8,\"off\":0,\"notes\":["
         "{\"s\":0,\"l\":1.5,\"p\":36,\"v\":0.8},{\"s\":2,\"l\":0.5,\"p\":43,\"v\":0.6},{\"s\":4,\"l\":3,\"p\":36,\"v\":0.8}]}]}]}";
}

// how far two recordings of the same notes are apart: the mean difference of their bands in dB
// slow: only how loud each band is over each third of the held note. A free oscillator beats differently every time it is played
double apart(const files::Pcm& a, const files::Pcm& b, bool slow = false) {
  al::pcopy::Meter m(48000);
  std::vector<float> x(al::pcopy::kCell), y(al::pcopy::kCell);
  double s = 0; int n = 0;
  for (double at : {0., 1., 2.}) {
    const size_t o = (size_t)(at * 48000), len = 48000;
    if (a.L.size() < o + len || b.L.size() < o + len) break;
    x.resize(al::pcopy::kCell); y.resize(al::pcopy::kCell);
    m.measure(&a.L[o], &a.R[o], len, .9, .1, x.data()); m.measure(&b.L[o], &b.R[o], len, .9, .1, y.data());
    if (slow) for (auto* c : {&x, &y}) {
      std::vector<float> o;
      for (int g = 0; g < 3; ++g) for (int q = 0; q < al::pcopy::kBands; ++q) {
        double e = 0;
        for (int t = 1 + g * 9; t < 10 + g * 9; ++t) e += std::pow(10., (*c)[(size_t)(t * al::pcopy::kBands + q)] / 10);
        o.push_back((float)(10 * std::log10(e / 9 + 1e-12)));
      }
      *c = std::move(o);
    }
    const float top = *std::max_element(x.begin(), x.end());
    for (size_t i = 0; i < x.size(); ++i) { const float u = std::max(x[i], top - 55), v = std::max(y[i], top - 55); if (u > top - 55 || v > top - 55) { s += std::fabs(u - v); ++n; } }
  }
  if (std::getenv("COPY_TRACE")) std::printf("       of it %.1f\n", n ? s / n : 99);
  return n ? s / n : 99;
}
files::Pcm heard(App& a, const std::string& more = "") {  // more: lanes that hold a plug-in's dials
  song::Engine::BounceJob j;
  const std::string out = a.out + "/heard.wav";
  j.scene = a.song()->trackRenderScene(0, song::Song::Render::Post, false, 48000);
  j.autoList = cmds::recordingAuto(*a.song(), 0, true);
  if (!more.empty()) { while (!j.autoList.empty() && j.autoList.back() != ']') j.autoList.pop_back(); if (j.autoList.empty()) j.autoList = "[]"; j.autoList.pop_back(); j.autoList += (j.autoList.size() > 1 ? "," : "") + more + "]"; }
  j.to = 8; j.tail = 1; j.out = out; j.seed = 1;
  bool done = false, good = false; std::string why;
  a.app->arrangement()->engine().bounce(j, a.out, [&](bool ok, std::string r) { done = true; good = ok; why = r; });
  a.until([&] { a.app->arrangement()->engine().poll(); return done; });
  files::Pcm p;
  check(good && files::readAudio(out, p, why), "the track can be heard " + (good ? "" : why));
  if (p.R.empty()) p.R = p.L;
  if (std::getenv("COPY_TRACE")) { static int no = 0; std::error_code e; fs::copy_file(out, a.out + "/heard" + std::to_string(++no) + ".wav", fs::copy_options::overwrite_existing, e); }
  return p;
}

// --plug NAME [--folder DIR]: an installed plug-in is copied and compared with itself. Nothing is saved but the test song.
int measurePlug(App& a, const std::string& name, const std::string& folder) {
  song::Song& S = *a.song();
  plug::PluginHost& H = a.app->plugins();
  plug::Found f;
  auto look = [&] { for (const plug::Found& x : H.list().plugins) if (x.inst && x.name.find(name) != std::string::npos && (f.name.empty() || x.name == name)) f = x; return !f.name.empty(); };
  bool done = false;
  H.scan([&](const std::string&) { done = true; }, folder.empty() ? std::vector<std::string>{} : std::vector<std::string>{folder});
  a.until([&] { return done && !H.scanning(); }, 600);
  check(look(), name + " is installed");
  if (f.name.empty()) { for (const plug::Found& x : H.list().plugins) if (x.inst) std::printf("     %s\n", x.name.c_str()); return 1; }
  std::printf("     %s, %s\n", f.name.c_str(), f.path.c_str());
  S.editTracks({0}, "Plug-in", [&](Value& t) {
    fm::ObjBuilder p, i;
    p.set(fm::key("name"), Value::str(f.name)); p.set(fm::key("key"), Value::str("kcopy1")); p.set(fm::key("path"), Value::str(f.path)); p.set(fm::key("uid"), Value::str(f.uid));
    i.set(fm::key("preset"), Value::str("vst3")); i.set(fm::key("vst3"), p.build());
    t = fm::objWith(t, fm::key("inst"), i.build());
  });
  a.app->arrangement()->edited(true);
  if (dev::plugWanted) dev::plugWanted("kcopy1");
  check(a.until([&] { const dev::PlugFace* q = dev::plugFace("kcopy1"); return q && q->def && !q->v.empty() && !a.app->arrangement()->engine().loading(); }, 120), "it loads and tells its dials");
  a.settle(1);
  copies::Plan p = copies::planFor(S, 0, std::getenv("COPY_FULL") != nullptr);
  const copies::Size z = copies::sizeOf(p);
  std::printf("     it has:");
  for (auto& d : copies::dialsOf(S, 0)) std::printf(" %s |", d.d.label.c_str());
  std::printf("\n     dials:");
  for (auto& d : p.dials) std::printf(" %s (%.0f %%)", d.d.label.c_str(), d.d.def);
  std::printf("\n     %d runs, %s expected\n", z.runs, copies::sizeText(z.bytes).c_str());
  const size_t D = p.dials.size();
  std::vector<std::pair<std::string, std::vector<double>>> places;
  std::vector<double> base;
  for (auto& d : p.dials) base.push_back(d.place(d.d.def));
  places.push_back({"untouched", base});
  for (size_t i = 0; i < D; ++i) for (double v : {.12, .62, .88}) { auto q = base; q[i] = v; places.push_back({"one", q}); }
  for (int n = 1; n <= 5; ++n) { std::vector<double> q; for (size_t i = 0; i < D; ++i) q.push_back(std::fmod(.31 + .6180339887 * n * (double)(i + 1), 1.0)); places.push_back({"all", q}); }
  const Value T = S.value().get("tracks");
  std::vector<files::Pcm> real;
  std::string hold, state;
  a.app->plugins().state("kcopy1", [&](std::string st) { state = std::move(st); });
  a.until([&] { return !state.empty(); });
  for (auto& [w, at] : places) {
    std::string lanes;
    for (size_t i = 0; i < D; ++i) {
      char b[64];
      std::snprintf(b, sizeof b, ",\"pts\":[0,%.6g,0],\"map\":[0,1]}", at[i]);
      lanes += (lanes.empty() ? "{" : ",{") + song::knobAddress(song::findKnob(T, "i:tb:" + p.dials[i].d.k)) + b;
    }
    if (hold.empty()) hold = lanes;
    real.push_back(heard(a, lanes));
  }
  const double twice = apart(real[0], heard(a, hold), true);
  bool back = false;  // the dials as they were
  a.app->plugins().load("kcopy1", state, [&](std::string) { back = true; });
  a.until([&] { return back; });
  heard(a);
  const double own = apart(real[0], heard(a), true);  // what the plug-in itself makes of its saved settings, without any copy
  std::printf("     its settings put back in: %.1f dB\n", own);
  a.settle(1);
  std::string why = "?";
  const auto t0 = std::chrono::steady_clock::now();
  auto w = copies::make(*a.app, p, [](double, double) {}, [&](std::string e) { why = e; });
  a.until([&] { return !copies::busy(); }, 900);
  check(why.empty() && S.isCopy(0), "the copy is made " + why);
  std::printf("     it took %.0f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  if (!S.isCopy(0)) return 1;
  std::map<std::string, std::pair<double, int>> sum, none;
  for (size_t k = 0; k < places.size(); ++k) {
    S.editTracks({0}, "Dials", [&](Value& t) {
      Value I = t.get("inst");
      for (size_t i = 0; i < D; ++i) I = fm::objWith(I, fm::key(p.dials[i].d.k), Value::num(p.dials[i].value(places[k].second[i])));
      t = fm::objWith(t, fm::key("inst"), I);
    });
    a.app->arrangement()->edited(true);
    const double e = apart(real[k], heard(a), true), n = apart(real[k], real[0], true);
    std::printf("     %-9s", places[k].first.c_str());
    for (double v : places[k].second) std::printf(" %.2f", v);
    std::printf("  copy %.1f dB, dials ignored %.1f dB\n", e, n);
    sum[places[k].first].first += e; ++sum[places[k].first].second;
    none[places[k].first].first += n;
  }
  if (std::getenv("COPY_TRACE")) std::printf("     untouched once more %.1f\n", [&] { S.editTracks({0}, "Dials", [&](Value& t) { Value I = t.get("inst"); for (size_t i = 0; i < D; ++i) I = fm::objWith(I, fm::key(p.dials[i].d.k), Value::num(p.dials[i].d.def)); t = fm::objWith(t, fm::key("inst"), I); }); return apart(real[0], heard(a), true); }());
  if (std::getenv("COPY_TRACE")) for (size_t k = 0; k < real.size(); ++k) std::printf("     loud %.1f\n", files::Pcm(real[k]).L.empty() ? 0. : 20 * std::log10(1e-6 + *std::max_element(real[k].L.begin(), real[k].L.end())));
  check(S.dropCopy(0) , "the real one is back");
  if (S.plugState("kcopy1") != state) {  // some plug-ins write the same settings another way each time: then the sound says it
    std::printf("     its saved settings are written another way (%zu and %zu bytes)\n", state.size(), S.plugState("kcopy1").size());
    a.app->arrangement()->edited(true);
    heard(a);  // the first after its settings came in is not to be trusted (copies.cpp)
    const double e = apart(real[0], heard(a), true);
    check(e <= std::max({1., twice * 1.5, own * 1.3}), "with its sound as before: " + std::to_string(e) + " dB");
  }
  S.undo();
  std::string err;
  S.save(a.out + "/plug.421", err);
  std::printf("RESULT %s: itself twice %.1f | untouched %.1f | one dial %.1f (ignored %.1f) | all %.1f (ignored %.1f) dB | song file %.1f MB, expected %s\n", f.name.c_str(), twice, sum["untouched"].first,
              sum["one"].first / std::max(1, sum["one"].second), none["one"].first / std::max(1, sum["one"].second), sum["all"].first / std::max(1, sum["all"].second), none["all"].first / std::max(1, sum["all"].second),
              (double)fs::file_size(a.out + "/plug.421") / 1e6, copies::sizeText(z.bytes).c_str());
  a.png("plug.png");
  return gFails ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef FN_ENGINE
  { int code = 0; if (song::pluginScannerChild(argc, argv, code)) return code; }
#endif
  std::string out = "copies-out", err, plugName, folder;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--out" && i + 1 < argc) out = argv[++i];
    else if (std::string(argv[i]) == "--engine") gEngine = true;
    else if (std::string(argv[i]) == "--plug" && i + 1 < argc) { plugName = argv[++i]; gEngine = true; }
    else if (std::string(argv[i]) == "--folder" && i + 1 < argc) folder = fs::absolute(argv[++i]).string();
  }
#ifdef FN_ENGINE
  if (gEngine) song::useThalamus(argv[0]);
#endif
  fs::create_directories(out);
  out = fs::absolute(out).string();
  fs::remove_all(out + "/state");
  fs::create_directories(out + "/state");
  {  // the description lies in the type
    dev::CopyFace f, g;
    f.name = "Diva ~ \"2\"; %"; f.color = 0xff123456; f.dials = {{"p12", "Cut|off", "%", 0, 100, 40, false}, {"cut", "Cutoff", "Hz", 20, 20000, 3000, true}}; f.versions = {"Version 2", "Söft"};
    const std::string t = dev::copyType(f);
    check(dev::readCopyType(t, g) && g.name == f.name && g.color == f.color && g.dials.size() == 2 && g.dials[0].label == "Cut|off" && g.dials[1].log && g.versions == f.versions, "a copy's type says all of it");
    const dev::DeviceDef* d = dev::Catalog::get().inst(t);
    check(d && d->name == f.name && d->param("p12") && d->param("cpv2") && d->param("cpcut") && !d->offered, "and the catalog knows it as a device");
  }
  const std::string file = out + "/copies.421";
  {
    song::Song s;
    Value v;
    check(fm::json::read(songText(), v, err) && s.openValue(v, "Copies") && s.save(file, err), "the test song saves " + err);
  }
  App a(out, file);
  song::Song& S = *a.song();
  if (!plugName.empty()) { const int bad = measurePlug(a, plugName, folder); std::fflush(stdout); std::_Exit(bad); }  // as the app quits: without the plug-ins' own leftovers
  const std::string was = fm::json::toText(S.trackValue(0));
  Value gClips;
  {
    copies::Plan p = copies::planFor(S, 0, false);
    std::string names;
    for (auto& d : p.dials) names += d.d.label + " ";
    check(p.dials.size() == 4 && p.notes == std::vector<int>({36, 43}), "it proposes four dials and the notes that are played: " + names);
    const copies::Size z = copies::sizeOf(p);
    p.full = true;
    const copies::Size f = copies::sizeOf(p);
    p.dials[0].steps = 9;
    check(z.bytes > 0 && f.bytes > z.bytes * 2 && copies::sizeOf(p).bytes > f.bytes, "the size is known before: " + copies::sizeText(z.bytes) + ", full " + copies::sizeText(f.bytes));
    double was = 0;
    for (int i = 0; i < copies::kDetailCount; ++i) {
      copies::Plan w = copies::planFor(S, 0, false, true);
      w.detail = i;
      w.notes = copies::notesOf(S, 0, true, i);
      const copies::Size n = copies::sizeOf(w);
      int runs = 0;
      for (const copies::Run& r : copies::runsOf(w)) runs += r.keeps;
      check(w.notes.front() <= copies::kLow && w.notes.back() >= copies::kHigh - copies::kDetails[i].every && n.bytes > was && runs == n.kept && w.notes.size() <= 128 && n.runs <= 160,
            std::string("the whole keyboard, ") + copies::kDetails[i].name + ": " + std::to_string(w.notes.size()) + " keys, " + copies::sizeText(n.bytes));
      was = n.bytes;
    }
  }
  // the question and the window
  a.app->arrangement()->selectTrack(0);
  check(cmds::freezeAsk(*a.app, {0}), "Freeze asks");
  a.settle(.5);
  a.png("1-question.png");
  check(a.pick("Keep dials…"), "with Keep dials among the answers");
  a.settle(.4);
  a.png("2-window.png");
  check(rest::findSheet("keep-dials") != nullptr, "its window opens");
  {
    ui::View* dots = nullptr;
    std::function<void(ui::View*)> go = [&](ui::View* v) { if (!dots && v->describe().find(", 5 steps") != std::string::npos) dots = v; for (auto& k : v->children()) go(k.get()); };
    go(rest::findSheet("keep-dials"));
    check(dots != nullptr, "each dial shows its steps as dots, five at first");
    if (dots) {
      const SkRect r = dots->winRect();
      const std::string n = dots->describe();
      a.drag({r.centerX(), r.centerY()}, {r.centerX() - 32, r.centerY()});
      check(dots->describe() != n && dots->describe().find(", 3 steps") != std::string::npos, "a drag makes them fewer: " + dots->describe());
      a.drag({r.centerX() - 32, r.centerY()}, {r.centerX(), r.centerY()});
    }
  }
  if (gEngine) {
    const files::Pcm real = heard(a);
    const auto t0 = std::chrono::steady_clock::now();
    check(a.pick("Record copy") && copies::busy(), "Record copy starts");
    a.settle(.3);
    a.png("3-recording.png");
    check(a.until([&] { return !copies::busy(); }, 150), "and ends");
    std::printf("     it took %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    a.settle(.8);
    check(S.isCopy(0) && S.tracks[0].copied && !S.tracks[0].frozen && !rest::findSheet("keep-dials"), "the track plays a copy, its clips stay open");
    a.app->devicesDock();
    a.png("4-copy.png");
    if (!S.isCopy(0)) { std::printf("%d checks, %d failed\n", gChecks, gFails); return 1; }
    const double same = apart(real, heard(a));
    check(same < 2.5, "untouched it sounds like the instrument: " + n2(same) + " dB apart");
    const Value T = S.value().get("tracks");
    const song::Knob k = song::findKnob(T, "i:tb:cut");
    check(k && k.def && k.def->unit == "Hz" && std::fabs(k.value - 3000) < 1, "its dial keeps its name, its numbers and its place");
    auto turn = [&](double hz) { S.editTracks({0}, "Cutoff", [&](Value& t) { t = fm::objWith(t, fm::key("inst"), fm::objWith(t.get("inst"), fm::key("cut"), Value::num(hz))); }); a.app->arrangement()->edited(true); a.settle(.3); };
    turn(500);
    const files::Pcm dark = heard(a);
    if (std::getenv("COPY_TRACE")) {
      std::printf("     again %s", n2(apart(dark, heard(a))).c_str());
      auto lev = [](const files::Pcm& p) { for (int k = 0; k < 8; ++k) { double e = 0; for (int i = 0; i < 24000; ++i) { const float v = p.L[(size_t)(k * 24000 + i)]; e += v * v; } std::printf(" %.1f", 10 * std::log10(e / 24000 + 1e-12)); } std::printf("\n"); };
      std::printf("\n     real"); lev(real); std::printf("     dark"); lev(dark);
      for (double hz : {3000., 2500., 1500., 1000., 700., 500., 200.}) { turn(hz); const files::Pcm q = heard(a); std::printf("     %g Hz: from real %s", hz, n2(apart(real, q)).c_str()); lev(q); }
      turn(500);
    }
    check(S.save(out + "/again.421", err), "it saves " + err);
    std::printf("     the song file is %.1f MB\n", (double)fs::file_size(out + "/again.421") / 1e6);
    check(cmds::unfreezeTracks(*a.app, {0}), "Unfreeze");
    a.settle(.4);
    check(!S.isCopy(0) && S.trackValue(0).get("inst").get("preset").str() == "wtab" && S.trackValue(0).get("inst").get("cut").num() == 500, "the real one is back, with the dial as it was turned");
    const files::Pcm rd = heard(a);
    if (std::getenv("COPY_TRACE")) fs::copy_file(a.out + "/heard.wav", a.out + "/real500.wav", fs::copy_options::overwrite_existing);
    const double off = apart(rd, dark), none = apart(rd, real);
    check(off < none * .6, "a turned dial does what the real one does: " + n2(off) + " dB apart (not turned: " + n2(none) + ")");
    for (int i = 0; i < 3; ++i) a.keyZ();
    check(fm::json::toText(S.trackValue(0)) == was, "undo goes back to the start");
    // stopped in the middle: nothing changes
    copies::open(*a.app, 0);
    a.settle(.3);
    check(a.pick("Record copy"), "once more");
    a.settle(.2);
    check(a.pick("Stop") && a.until([&] { return !copies::busy(); }, 60) && fm::json::toText(S.trackValue(0)) == was, "Stop changes nothing");
    {  // the whole keyboard: a key the track never played sounds as the instrument does there
      auto high = [&] {
        S.editTracks({0}, "Other keys", [&](Value& t) {
          fm::json::read("[{\"id\":\"cb\",\"name\":\"Bass\",\"start\":0,\"len\":8,\"off\":0,\"notes\":[{\"s\":0,\"l\":1.5,\"p\":64,\"v\":0.8},{\"s\":2,\"l\":0.5,\"p\":72,\"v\":0.4},{\"s\":4,\"l\":3,\"p\":60,\"v\":1}]}]", gClips, err);
          t = fm::objWith(t, fm::key("clips"), gClips);
        });
        a.app->arrangement()->edited(true);
        const files::Pcm q = heard(a);
        S.undo();
        a.app->arrangement()->edited(true);
        return q;
      };
      const files::Pcm want = high();
      copies::open(*a.app, 0);
      a.settle(.3);
      const std::string standard = std::string("★ Standard · ") + copies::sizeText(copies::sizeOf(copies::planFor(S, 0, false, true)).bytes);
      check(a.pick("Live") && a.find("★ Fine · 102 MB"), "for Live it recommends Fine");
      check(a.pick("Sending") && a.find("★ Light · 38 MB"), "for Sending it recommends Light");
      check(a.pick("Instrument") && a.find(standard) && a.find("Every key · 340 MB"), "the window shows each closeness with its size");
      a.png("5-keys.png");
      check(a.pick("Snapshot") && !a.find("Add sound as it is now"), "a snapshot is samples only: no dials, no versions");
      a.png("6-snapshot.png");
      check(a.pick("Dynamic snapshot") && a.find("Add sound as it is now"), "a dynamic snapshot has them again");
      if (rest::Sheet* sh = rest::findSheet("keep-dials")) sh->close();
      a.settle(.3);
      {  // a snapshot records and plays with no dial at all
        std::string done = "?";
        copies::Plan still = copies::planFor(S, 0, false, false);
        still.dials.clear();
        copies::make(*a.app, still, [](double, double) {}, [&](std::string e) { done = e; });
        check(a.until([&] { return !copies::busy(); }, 150) && done.empty() && S.isCopy(0), "a snapshot is recorded " + done);
        if (S.isCopy(0)) {
          const double d = apart(real, heard(a));
          check(d < 2.5, "and sounds like the instrument: " + n2(d) + " dB apart");
          S.undo();
          a.app->arrangement()->edited(true);
        }
      }
      {  // eight dials, the most a dynamic snapshot keeps
        copies::Plan many = copies::planFor(S, 0, false, false);
        for (const copies::Dial& d : copies::dialsOf(S, 0))
          if ((int)many.dials.size() < copies::kDials && std::none_of(many.dials.begin(), many.dials.end(), [&](const copies::Dial& o) { return o.d.k == d.d.k; })) many.dials.push_back(d);
        std::string done = "?";
        const size_t n = many.dials.size();
        for (copies::Dial& d : many.dials) d.steps = std::min(d.steps, 3);
        copies::make(*a.app, many, [](double, double) {}, [&](std::string e) { done = e; });
        check(n == 8 && a.until([&] { return !copies::busy(); }, 400) && done.empty() && S.isCopy(0), "eight dials are recorded " + done);
        if (S.isCopy(0)) {
          dev::CopyFace face;
          check(dev::readCopyType(std::string(S.trackValue(0).get("inst").get("preset").str()), face) && face.dials.size() == 8, "the copy has all eight");
          const double d = apart(real, heard(a));
          check(d < 3, "untouched it sounds like the instrument: " + n2(d) + " dB apart");
          S.undo();
          a.app->arrangement()->edited(true);
        }
      }
      {  // several tracks in one go, one after the other
        S.duplicateTracks({0});
        a.app->arrangement()->edited(true);
        a.settle(.3);
        check(S.tracks.size() == 2 && copies::plugTracks(S).empty(), "two tracks, neither with a plug-in");
        int made = -1, last = 0;
        std::string end = "?";
        std::vector<copies::Plan> two{copies::planFor(S, 0, false, false), copies::planFor(S, 1, false, false)};
        copies::makeAll(*a.app, two, [&](int i, double, double) { last = std::max(last, i); }, [&](int n, std::string e) { made = n; end = e; });
        check(a.until([&] { return made >= 0; }, 400) && made == 2 && end.empty() && last == 1 && S.isCopy(0) && S.isCopy(1), "both are recorded in one go " + end);
        for (int i = 0; i < 3; ++i) S.undo();
        a.app->arrangement()->edited(true);
        a.settle(.3);
        check(S.tracks.size() == 1 && !S.isCopy(0), "undo takes it back");
      }
      std::string why = "?";
      const copies::Plan p = copies::planFor(S, 0, false, true);
      const auto t1 = std::chrono::steady_clock::now();
      copies::make(*a.app, p, [](double, double) {}, [&](std::string e) { why = e; });
      check(a.until([&] { return !copies::busy(); }, 600) && why.empty() && S.isCopy(0), "the whole keyboard is recorded " + why);
      std::printf("     it took %.1f s, expected %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count(), copies::sizeText(copies::sizeOf(p).bytes).c_str());
      if (S.isCopy(0)) {
        const double e = apart(want, high());
        check(e < 4, "keys it never played sound like the instrument: " + n2(e) + " dB apart");
        check(S.save(out + "/keys.421", err), "it saves " + err);
        std::printf("     the song file is %.1f MB\n", (double)fs::file_size(out + "/keys.421") / 1e6);
        S.undo();
      }
    }
    fs::copy_file(out + "/again.421", out + "/third.421", fs::copy_options::overwrite_existing);  // under its own name it is the song that is open
    check(a.app->openSong(out + "/third.421") && a.until([&] { return a.song() && a.song()->tracks.size() == 1 && a.song()->isCopy(0); }), "the saved song opens");
    a.settle(.6);
    const double back = apart(dark, heard(a));
    check(a.song()->isCopy(0) && back < .5, "with the copy, and the same sound: " + n2(back) + " dB apart");
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
