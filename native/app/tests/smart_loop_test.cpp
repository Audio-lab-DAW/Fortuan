// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the smart loop (song/smart_loop.h, arrange/smart_loop.cpp, docs/native-ui/smart-loop.md).
//   fortuan_native_smart_loop_test --out DIR   (exit 0 = every check passed; PNGs go to DIR)
// First which bars it picks in small songs whose best loop is known, then L, the button, its menu and the ruler in the app.
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "arrange/arrange.h"
#include "arrange/quick.h"
#include "core/app_core.h"
#include "devices/catalog.h"
#include "ease/holds.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "pianoroll/piano_roll.h"
#include "platform/fontmgr.h"
#include "song/smart_loop.h"
#include "arrange/loop_hand.h"
namespace fs = std::filesystem;
using namespace fn;
using T = ui::ArrangeScreen::Tool;

namespace {
int gFails = 0;
std::string gOut;
double gClock = 100;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
bool same(double a, double b, double e = 1e-4) { return std::fabs(a - b) < e; }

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

struct Rig {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  ui::ArrangeScreen* A;
  song::Song* S = nullptr;
  std::string dir;
  double now = 0;
  int W = 1440, H = 1000, songs = 0;
  explicit Rig(const std::string& d) : dir(d) {
    fs::create_directories(d + "/settings");
    host.dir = d + "/settings";
    app = std::make_unique<AppCore>(host, 50, false);
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
    app->showArrangement(true);
    A = app->arrangement();
  }
  ~Rig() { app->frame().shutdown(); }
  // an audio track (c1 at 0, 8 beats; c2 at 32), an instrument track (m1 at 4, 6 beats, three notes), an empty one, a muted one
  void fresh() {
    const std::string pluck = fm::json::toText(dev::newInst(*dev::Catalog::get().inst("pluck")));
    const std::string text = R"({"bpm":120,"tracks":[
      {"id":"t1","kind":"audio","name":"Beat","color":"#f72585","vol":0.8,"pan":0,"fx":[],"clips":[
        {"id":"c1","name":"Loop","buf":"b1","start":0,"len":8,"off":0,"dur":4},{"id":"c2","name":"Loop","buf":"b1","start":32,"len":4,"off":2,"dur":4}]},
      {"id":"t2","kind":"inst","name":"Pluck","color":"#80ed99","vol":0.8,"pan":0,"fx":[],"inst":)" + pluck + R"(,"clips":[
        {"id":"m1","name":"Notes","start":4,"len":6,"off":0,"notes":[{"s":0,"l":2,"p":57,"v":0.8},{"s":2,"l":1,"p":60,"v":0.8},{"s":3,"l":1,"p":64,"v":0.8}]}]},
      {"id":"t3","kind":"inst","name":"Empty","color":"#4cc9f0","vol":0.8,"pan":0,"fx":[],"inst":)" + pluck + R"(,"clips":[]},
      {"id":"t4","kind":"audio","name":"Quiet","color":"#ffd166","vol":0.8,"pan":0,"mute":true,"fx":[],"clips":[
        {"id":"q1","name":"Loop","buf":"b1","start":16,"len":8,"off":0,"dur":4}]}]})";
    fm::Value v;
    std::string err;
    if (!fm::json::read(text, v, err)) { check(false, "the test song reads: " + err); return; }
    auto s = std::make_unique<song::Song>();
    s->openValue(v, "quick test " + std::to_string(++songs));
    s->writeAudio(dir + "/audio" + std::to_string(songs), err);
    std::vector<float> x(4 * 48000);
    for (size_t i = 0; i < x.size(); ++i) x[i] = 0.4f * (float)std::sin(i * 0.03);
    if (s->addAudioAs("b1", x, x, 48000, err).empty()) check(false, "the test audio: " + err);
    A->openSong(std::move(s));
    S = A->song();
    A->setTool(T::Pointer);
    A->focus();
    A->locate(60);  // out of the way: its line can be grabbed in the tracks
    settle();
    until([&] { return !A->engine().loading(); });
  }
  void frame(double dt = 1 / 60.0) {
    now += dt;
    gClock += dt;
    if (!app->needsFrame(now)) return;
    app->draw(surf->getCanvas(), W, H, 1, now);
    app->frameDone({2.0, -1, dt * 1000});
  }
  void settle(double s = .3) { for (double t = 0; t < s; t += 1 / 60.0) frame(); }
  bool until(const std::function<bool()>& f, double secs = 20) {
    for (int i = 0; i < secs * 200; ++i) { if (f()) return true; frame(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
    return f();
  }
  void shot(const std::string& name) {
    app->draw(surf->getCanvas(), W, H, 1, now, true);
    SkPixmap pm;
    surf->peekPixels(&pm);
    SkFILEWStream f((gOut + "/" + name + ".png").c_str());
    SkPngEncoder::Encode(&f, pm, {});
  }
  void down(Key k, uint32_t m = 0, bool repeat = false) { app->key({true, repeat, k, m}); frame(); }
  void up(Key k, uint32_t m = 0) { app->key({false, false, k, m}); frame(); }
  void tap(Key k, uint32_t m = 0) { down(k, m); up(k, m); }
  void at(PointerEvent::Kind k, float x, float y, uint32_t mods = 0) { app->pointer({k, x, y, 0, 1, mods}); frame(); }
  void press(float x, float y, uint32_t mods = 0) { at(PointerEvent::Move, x, y, mods); at(PointerEvent::Down, x, y, mods); }
  void drag(float x0, float y0, float x1, float y1, uint32_t mods = 0) {
    press(x0, y0, mods);
    for (int i = 1; i <= 6; ++i) at(PointerEvent::Move, x0 + (x1 - x0) * i / 6, y0 + (y1 - y0) * i / 6, mods);
    at(PointerEvent::Up, x1, y1, mods);
  }
  float x(double beat) const { return A->timeline()->winRect().left() + float((beat - A->view().x0) * A->view().ppb); }
  float y(int track, float in = .6f) const { return A->timeline()->winRect().top() + A->rowTop(track) - A->view().y0 + A->rowHeight(track) * in; }
  const song::Clip* clip(const std::string& id) { int t, c; return S->findClip(id, t, c) ? &S->tracks[(size_t)t].clips[(size_t)c] : nullptr; }
  std::string song() const { return fm::json::toText(S->value()); }
  size_t steps() const { return S->history().undoSteps().size(); }
  bool even(int track, double from, double each, size_t n) const {  // n clips of this length, one after another
    std::vector<double> at;
    for (const song::Clip& c : S->tracks[(size_t)track].clips) if (c.start > from - 1e-3 && c.start < from + each * n - 1e-3) { if (!same(c.len, each, 1e-3)) return false; at.push_back(c.start); }
    std::sort(at.begin(), at.end());
    if (at.size() != n) return false;
    for (size_t i = 0; i < n; ++i) if (!same(at[i], from + each * i, 1e-3)) return false;
    return true;
  }
};


using song::SmartLoop;
using song::SmartLoopAsk;
constexpr double kSr = 48000;

// a beat of `bars` bars: a kick on 1 and 3, a hat on every eighth, a tone per bar. shift = seconds every sound comes early
std::vector<float> beatSound(int bars, double bpm, double shift, const std::vector<int>& tones) {
  const double spb = 60 / bpm;
  std::vector<float> x((size_t)(bars * 4 * spb * kSr) + 1);
  auto add = [&](double at, double secs, auto f) {
    const long i0 = std::lround((at - shift) * kSr);
    for (long i = 0; i < (long)(secs * kSr); ++i) if (i0 + i >= 0 && i0 + i < (long)x.size()) x[(size_t)(i0 + i)] += (float)f(i / kSr);
  };
  uint32_t r = 7;
  for (int b = 0; b < bars; ++b) {
    const double hz = 440 * std::pow(2, (tones[(size_t)b % tones.size()] - 69) / 12.0);
    add(b * 4 * spb, 4 * spb, [&](double t) { return 0.12 * std::sin(6.2832 * hz * t) * std::min(1.0, std::min(t, 4 * spb - t) * 50); });
    for (int k = 0; k < 8; ++k) {
      if (k % 4 == 0) add((b * 4 + k / 2.0) * spb, .2, [](double t) { return 0.7 * std::exp(-t * 18) * std::sin(6.2832 * (50 * t + 3 * (1 - std::exp(-t * 40)))) + 0.3 * std::exp(-t * 400); });
      add((b * 4 + k / 2.0) * spb, .04, [&](double t) { r = r * 1664525 + 1013904223; return 0.15 * std::exp(-t * 90) * ((r >> 16) / 32768.0 - 1); });
    }
  }
  return x;
}
std::string noteList(const std::vector<std::array<double, 3>>& n) {
  std::string s = "[";
  for (const auto& [at, len, p] : n) s += (s.size() > 1 ? "," : "") + std::string("{\"s\":") + std::to_string(at) + ",\"l\":" + std::to_string(len) + ",\"p\":" + std::to_string((int)p) + ",\"v\":0.8}";
  return s + "]";
}
std::unique_ptr<song::Song> songOf(const std::string& tracks, const std::string& more = "") {
  fm::Value v;
  std::string err;
  if (!fm::json::read("{\"bpm\":120" + more + ",\"tracks\":[" + tracks + "]}", v, err)) { check(false, "the test song reads: " + err); return nullptr; }
  auto s = std::make_unique<song::Song>();
  s->openValue(v, "smart loop");
  return s;
}
std::string notesTrack(const std::string& id, double bars, const std::vector<std::array<double, 3>>& n) {
  return "{\"id\":\"" + id + "\",\"kind\":\"inst\",\"name\":\"" + id + "\",\"vol\":0.8,\"pan\":0,\"fx\":[],\"clips\":[{\"id\":\"c" + id + "\",\"start\":0,\"off\":0,\"len\":" + std::to_string(bars * 4) + ",\"notes\":" + noteList(n) + "}]}";
}
std::string soundTrack(double bars) {
  return "{\"id\":\"a\",\"kind\":\"audio\",\"name\":\"Beat\",\"vol\":0.8,\"pan\":0,\"fx\":[],\"clips\":[{\"id\":\"ca\",\"buf\":\"b1\",\"start\":0,\"off\":0,\"len\":" + std::to_string(bars * 4) + ",\"dur\":" + std::to_string(bars * 2) + "}]}";
}
void hear(song::Song& s, const std::vector<float>& x) {
  song::Peaks& P = s.peaks["b1"];
  P = {};
  song::peaksFrom(x, x, kSr, P);
  P.pitches = song::pitchesOf(x, x, kSr);
}
SmartLoop best(const song::Song& s, double beat, int bars = 0, bool wait = true, bool playing = true) {
  const auto L = song::smartLoops(s, {beat, bars, wait, playing});
  return L.empty() ? SmartLoop{} : L[0];
}
std::string say(const SmartLoop& L) { char t[90]; std::snprintf(t, sizeof t, " (%.4f to %.4f, seam %.2f)", L.a, L.b, L.seam); return t; }
bool lies(const SmartLoop& L, double a, double b, double e = 1e-6) { return std::fabs(L.a - a) < e && std::fabs(L.b - b) < e; }

void testPicks() {
  std::puts("\n== which bars");
  // chords of four bars, over and over; a hat all the time
  std::vector<std::array<double, 3>> chords, hats;
  const int root[4] = {57, 53, 60, 55};
  for (int b = 0; b < 32; ++b) for (int k : {0, 4, 7}) chords.push_back({b * 4.0, 4, (double)(root[b % 4] + k)});
  for (int i = 0; i < 32 * 8; ++i) hats.push_back({i * .5, .2, 42});
  auto s = songOf(notesTrack("k", 32, chords) + "," + notesTrack("h", 32, hats));
  if (!s) return;
  SmartLoop L = best(*s, 21.3);
  check(lies(L, 16, 32) && L.seam > .99, "Four chords over and over: the four bars the playhead is in" + say(L));
  L = best(*s, 21.3, 8);
  check(L.b - L.a == 32 && L.a <= 21.3 && L.b > 22, "Eight bars asked: eight bars" + say(L));
  L = best(*s, 31.5);
  check(L.b > 32.4 && L.seam > .99, "Half a beat before the end of a phrase: not a loop that turns at once" + say(L));
  L = best(*s, 21.3, 4, false);
  check(lies(L, 6, 22), "At once: the four bars just heard, from the next beat on" + say(L));
  L = best(*s, 21.95, 4, false);
  check(lies(L, 7, 23), "At once, the next beat is too near: the one after it" + say(L));
  L = best(*s, 21.3, 1, false, false);
  check(lies(L, 21, 25), "At once with the song stopped: from the beat under the playhead" + say(L));
  bool all = true, in = true;
  for (double b = 0; b < 127; b += .37) for (int n : {0, 1, 2, 4, 8, 16}) for (bool w : {true, false}) {
    const SmartLoop q = best(*s, b, n, w);
    all &= q.b > q.a;
    in &= q.b > b && q.a <= b + 4 + 1e-6;
  }
  check(all && in, "Every place in the song gets a loop, and the playhead never has to jump back into it");
  {  // the fourth bar of each phrase has a note held into the next one, except at bar 9
    auto held = chords;
    for (int b = 1; b < 32; b += 2) held.push_back({b * 4.0 + 2, 4, 76.0 + b % 5});
    auto t = songOf(notesTrack("k", 32, held));
    const SmartLoop q = best(*t, 21.3, 1);
    check(std::fabs(q.b - q.a - 4) < 1e-6 && q.b > 21.3, "One bar with held notes about" + say(q));
    const SmartLoop p = best(*t, 2, 2);
    check(p.b - p.a == 8, "Two bars" + say(p));
  }
  {  // a break: bars 9 to 12 have no hats. The loop stays on one side of it
    std::vector<std::array<double, 3>> h;
    for (int i = 0; i < 32 * 8; ++i) if (i < 64 || i >= 96) h.push_back({i * .5, .2, 42});
    auto t = songOf(notesTrack("k", 32, chords) + "," + notesTrack("h", 32, h));
    const SmartLoop q = best(*t, 30);
    check(q.b <= 32 && q.a <= 30, "Just before a break: the loop ends where the break begins" + say(q));
    const SmartLoop p = best(*t, 33);
    check(lies(p, 32, 48), "In the break: the break" + say(p));
  }
  {  // a large song: the key and the pointer on the button must not be felt
    std::string many;
    for (int i = 0; i < 80; ++i) many += (i ? "," : "") + notesTrack("t" + std::to_string(i), 32, chords);
    auto t = songOf(many);
    const auto t0 = std::chrono::steady_clock::now();
    const SmartLoop q = best(*t, 61);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    check(q.b > q.a && ms < 400, "80 tracks: " + std::to_string((int)ms) + " ms");
  }
  {
    auto t = songOf(notesTrack("k", 32, chords), R"(,"sigN":3,"sigD":4)");
    const SmartLoop q = best(*t, 13, 2);
    check(std::fmod(q.a, 3) < 1e-6 && std::fabs(q.b - q.a - 6) < 1e-6, "3/4: whole bars of three" + say(q));
  }
}

void testSounds() {
  std::puts("\n== recordings");
  const std::vector<int> four{57, 53, 60, 55}, one{57};
  auto s = songOf(soundTrack(16));
  hear(*s, beatSound(16, 120, 0, four));
  SmartLoop L = best(*s, 21.3);
  check(lies(L, 16, 32, .02) && L.seam > .9, "A recording whose chords go round every four bars: those four bars" + say(L));
  const SmartLoop two = best(*s, 21.3, 2);
  check(two.seam < L.seam - .05, "Two of its bars go round worse, and it knows" + say(two));
  hear(*s, beatSound(16, 120, .012, four));
  L = best(*s, 21.3);
  const double early = (16 - L.a) * 500, len = L.b - L.a;
  check(early > 12 && early < 24 && std::fabs(len - 16) < 1e-6, "Hits 12 ms before the line: both ends stand before the hit, the length stays" + say(L));
  hear(*s, beatSound(16, 120.6, 0, one));
  L = best(*s, 1, 4);
  check(std::fabs((L.b - L.a) - 16 * 120 / 120.6) < .012, "A recording a little faster than the song: the end lies on its own beat" + say(L));
  // one sound without a song, as Sound Lab has it
  const auto x = beatSound(8, 97, -.05, one);
  const auto q = song::smartLoops(x, {}, kSr, 97, .05, {5, 2, true, true});
  check(!q.empty() && std::fabs(q[0].b - q[0].a - 8) < .02 && q[0].b > 5 && q[0].seam > .85, "One sound at a known tempo" + (q.empty() ? "" : say(q[0])));
}

void testApp(Rig& R) {
  std::puts("\n== in the app");
  R.fresh();
  ui::ArrangeScreen* A = R.A;
  std::vector<std::array<double, 3>> n;
  for (int b = 0; b < 40; ++b) for (int k = 0; k < 4; ++k) n.push_back({b * 4.0 + k, .5, 57.0 + b % 4});
  A->openSong(songOf(notesTrack("k", 40, n)));
  R.S = A->song();
  song::Song* S = R.S;
  A->focus();
  R.settle();
  auto on = [&](double a, double b) { return S->loopOn && same(S->loopA, a) && same(S->loopB, b); };
  A->locate(21);
  R.tap(Key::L);
  check(on(16, 32), "L: the four bars at the playhead");
  R.shot("loop");
  R.tap(Key::L);
  check(!S->loopOn, "L again: off");
  A->locate(70);
  R.tap(Key::L);
  check(on(64, 80), "The playhead went on: L loops where it is now");
  R.tap(Key::L, kAlt | kShift);
  check(S->loopOn && !on(64, 80) && S->loopA <= 70 && S->loopB > 70, "Alt+Shift+L: the next best one, the playhead is in it");
  A->locate(8);
  check(!S->loopOn, "A click outside: the loop is off");
  A->loopTo(true, 40, 44);
  A->locate(8);
  check(on(40, 44), "A loop drawn by hand stays on");
  A->toggleLoop();
  A->locate(41);
  R.tap(Key::L);
  check(on(40, 44), "In a loop drawn by hand L brings that one back");
  R.tap(Key::L);
  A->locate(100);
  R.tap(Key::L);
  check(on(96, 112), "Elsewhere L leaves it for the bars there");
  auto& P = R.app->frame().prefs;
  auto* btn = A->findControl("transport.loop")->view;
  auto menu = [&] { const SkRect r = btn->winRect(); R.app->pointer({PointerEvent::Move, r.centerX(), r.centerY(), 0, 1, 0}); R.app->pointer({PointerEvent::Down, r.centerX(), r.centerY(), 1, 1, 0}); R.app->pointer({PointerEvent::Up, r.centerX(), r.centerY(), 1, 1, 0}); R.settle(); };
  menu();
  R.shot("menu");
  R.tap(Key::Escape);
  A->setPref("arrange.loopLength", "2");
  R.tap(Key::L); R.tap(Key::L);
  check(S->loopOn && same(S->loopB - S->loopA, 8) && S->loopA <= 100, "Two bars set: two bars");
  A->setPref("arrange.loopLength", "");
  R.tap(Key::L);
  const SkRect r = btn->winRect();
  R.at(PointerEvent::Move, 500, 400);
  R.at(PointerEvent::Move, r.centerX(), r.centerY());
  R.settle(.1);
  R.shot("hint");
  check(!S->loopOn, "The pointer on the button only shows it");
  R.at(PointerEvent::Move, 500, 400);
  A->setPref("arrange.loopAt", "last");
  A->locate(8);
  const double la = S->loopA, lb = S->loopB;
  R.tap(Key::L);
  check(on(la, lb), "Best bars off: the last loop comes back, as before");
  R.tap(Key::L);
  P.reset("arrange.loopAt");
  // while it plays: the playhead goes on without a jump and comes round at the end
  A->locate(20);
  A->setPref("arrange.loopLength", "1");
  A->play(20);
  R.until([&] { return A->beatNow() > 20.6; });
  const double before = A->beatNow();
  R.tap(Key::L);
  const double a = S->loopA, b = S->loopB;
  R.settle(.05);
  check(S->loopOn && same(b - a, 4) && A->beatNow() >= before && A->beatNow() < before + 1.5, "Playing: L does not move the playhead");
  double top = 0, was = before;
  bool round = R.until([&] { const double now = A->beatNow(); if (now < was - 1) return true; top = std::max(top, now); was = now; return false; }, 12);
  check(round && top > b - .5 && top <= b + .3 && A->beatNow() >= a - .3, "It plays to the loop's end and goes round there");
  A->stop();
  A->setPref("arrange.loopLength", "");
  // the marks while an end is dragged
  A->locate(20);
  if (!S->loopOn) R.tap(Key::L);
  A->loopTo(true, 16, 24);
  R.settle();
  const float y = A->ruler()->winRect().top() + 5;
  R.press(R.x(24) - 1, y);
  for (int i = 1; i < 8; ++i) R.at(PointerEvent::Move, R.x(24) + i * 4, y);
  bool star = false, real = true;
  for (const auto& m : A->smartMarkList()) { star |= m.best && m.bars == 4 && m.at == 32; real &= m.at == 16 + m.bars * 4; }
  check(star && real, "An end in the hand: marks at real lengths only, a star at four bars");
  R.at(PointerEvent::Move, R.x(32) + 5, y);
  check(same(S->loopB, 32), "Close to a mark the end goes onto it");
  R.shot("marks");
  R.at(PointerEvent::Up, R.x(24) + 28, y);
  check(A->smartMarkList().empty(), "Let go: they are gone");
}
}  // namespace

int main(int argc, char** argv) {
  gOut = "smart-loop-out";
  for (int i = 1; i + 1 < argc; i += 2) if (std::string(argv[i]) == "--out") gOut = argv[i + 1];
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  fs::remove_all(gOut);
  fs::create_directories(gOut);
  gOut = fs::absolute(gOut).string();
  testPicks();
  testSounds();
  { Rig R(gOut); testApp(R); }
  std::printf("\n%d failed\n", gFails);
  return gFails ? 1 : 0;
}
