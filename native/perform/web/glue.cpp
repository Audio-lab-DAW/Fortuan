// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Push live performer in a web page (Pad Lab): the same code as in the app, compiled to WebAssembly. One copy runs on the page and
// learns, one in the sound worker and plays; what was learned goes over as numbers.
//   zig c++ -target wasm32-wasi -mexec-model=reactor -O3 -s -fno-exceptions -std=c++20 -I../.. glue.cpp ../{adapt,links,shapes,stage}.cpp -o perform.wasm
#include <cstdio>
#include <cstdlib>
#include <string>

#include "perform/adapt.h"
#include "perform/stage.h"

using namespace fn::perform;
#define API(name) extern "C" __attribute__((export_name(#name)))

namespace {
std::shared_ptr<Stems> gStems = std::make_shared<Stems>();
Section gSong;
std::vector<Vary> gVary;
std::vector<Hit> gHits;
Learned gLearned, gBase;
Adapt gAdapt;
std::unique_ptr<Set> gSet, gOld;
Stage gStage;
std::string gText;
std::vector<double> gWire;
float gL[1024], gR[1024], gSaid[5];
int gCols = 8, gRows = 8, gFill = 1, gNext = 1;
bool gStarted = false;

Learned filled() {  // which free pads vary the song: none, those in and beside a shape, or all
  Learned l = gLearned;
  if (gFill == 1) return l;
  std::vector<char> used((size_t)(gCols * gRows));
  for (auto& s : l.shapes) for (int p : s.pads) used[(size_t)p] = 1;
  for (auto& s : l.shapes) { if (gFill == 0) s.holes.clear(); s.around.clear(); }
  if (gFill == 0 || l.shapes.empty()) return l;
  for (int p = 0; p < gCols * gRows; ++p) {
    if (used[(size_t)p]) continue;
    Shape* best = nullptr;
    double least = 1e9;
    for (auto& s : l.shapes) for (int q : s.pads) if (const double d = std::hypot(p % gCols - q % gCols, p / gCols - q / gCols); d < least) least = d, best = &s;
    if (best) best->around.push_back(p);
  }
  return l;
}

Learned fromWire() {
  size_t i = 1;
  auto get = [&] { return i < gWire.size() ? gWire[i++] : 0.; };
  Learned l;
  l.late = get();
  for (int n = (int)get(); n > 0; --n) {
    Link k;
    k.pad = (int)get(); k.stem = (int)get(); k.kind = (int)get(); k.note = (int)get(); k.sure = (float)get();
    for (int m = (int)get(); m > 0; --m) k.slices.push_back((int)get());
    for (int m = (int)get(); m > 0; --m) k.heads.push_back((int)get());
    l.links.push_back(std::move(k));
  }
  for (int n = (int)get(); n > 0; --n) {
    Shape s;
    for (auto* v : {&s.pads, &s.holes, &s.around}) for (int m = (int)get(); m > 0; --m) v->push_back((int)get());
    l.shapes.push_back(std::move(s));
  }
  return l;
}
}  // namespace

API(song) void song(double rate, double frames, double pre, int lead, double bpm, double len) {
  gStems->rate = rate; gStems->frames = (long long)frames; gStems->pre = (long long)pre; gStems->lead = lead;
  gSong.bpm = bpm; gSong.len = len;
}
API(stem) void stem(int n) { gStems->stem.emplace_back(); gStems->stem.back().l.resize((size_t)n); gStems->stem.back().r.resize((size_t)n); }
API(stemAt) float* stemAt(int i, int right) { auto& s = gStems->stem[(size_t)i]; return right ? s.r.data() : s.l.data(); }
API(slice) void slice(int id, int st, int kind, int note, double at, double len, double gain, int h0, int h1, int alike) {
  gSong.slices.push_back({id, st, kind, note, at, len, (float)gain});
  if (h1 > h0) gStems->holds.push_back({id, h0, h1, alike != 0});
}
API(vary) void vary(int id, int of, double amount, int n, int h0, int h1, int alike) {
  gVary.push_back({id, of, (float)amount});
  if (!n) return;
  Sound s;
  s.l.resize((size_t)n); s.r.resize((size_t)n); s.hold0 = h0; s.hold1 = h1; s.alike = alike != 0;
  gStems->varied.push_back({id, std::move(s)});
}
API(varyAt) float* varyAt(int i, int right) { auto& s = gStems->varied[(size_t)i].second; return right ? s.r.data() : s.l.data(); }
API(ready) void ready() { matchVaried(*gStems, gSong, gVary); }  // all sounds are in

// the page's half: hits in, links out
API(forget) void forget() { gHits.clear(); gLearned = {}; gBase = {}; gNext = 1; }
API(more) void more() { gHits.clear(); gBase = gLearned; }  // what is noted from now on is added to what is known
API(back) void back() {  // room(n) holds the numbers of wire(1): a map that was kept
  auto before = gLearned.shapes;
  gLearned = fromWire();
  gLearned.shapes = shapesOf(gSong, gLearned.links, gCols, gRows);
  keepIds(before, gLearned.shapes, gNext);
  more();
}
API(note) void note(int pad, double beat) { gHits.push_back({pad, beat, 1}); }
API(learnNow) void learnNow() {
  auto before = gLearned.shapes;
  gLearned = learnMore(gSong, gBase, gHits, gCols, gRows);
  keepIds(before, gLearned.shapes, gNext);
}
API(wire) double* wire(int fill) {  // [count of numbers, late, links: n (pad stem kind note sure n ids..), shapes: n (pads, holes, around)]
  gFill = fill;
  const Learned l = filled();
  auto& w = gWire;
  w = {0, l.late, (double)l.links.size()};
  for (auto& k : l.links) { for (double x : {(double)k.pad, (double)k.stem, (double)k.kind, (double)k.note, (double)k.sure, (double)k.slices.size()}) w.push_back(x); for (int i : k.slices) w.push_back(i); w.push_back((double)k.heads.size()); for (int i : k.heads) w.push_back(i); }
  w.push_back((double)l.shapes.size());
  for (auto& s : l.shapes) for (auto* v : {&s.pads, &s.holes, &s.around}) { w.push_back((double)v->size()); for (int p : *v) w.push_back(p); }
  w[0] = (double)w.size();
  return w.data();
}
API(tell) const char* tell() {  // for drawing
  gText = "{\"late\":" + std::to_string(gLearned.late) + ",\"home\":" + std::to_string(homePad(gLearned, gCols, gRows)) + ",\"links\":[";
  auto list = [](const std::vector<int>& v) { std::string o = "["; for (size_t i = 0; i < v.size(); ++i) o += (i ? "," : "") + std::to_string(v[i]); return o + "]"; };
  for (size_t i = 0; i < gLearned.links.size(); ++i) {
    auto& k = gLearned.links[i];
    gText += std::string(i ? "," : "") + "{\"pad\":" + std::to_string(k.pad) + ",\"stem\":" + std::to_string(k.stem) + ",\"kind\":" + std::to_string(k.kind) + ",\"sure\":" + std::to_string(k.sure) + ",\"slices\":" + list(k.slices) + ",\"heads\":" + list(k.heads) + "}";
  }
  gText += "],\"shapes\":[";
  for (size_t i = 0; i < gLearned.shapes.size(); ++i) {
    auto& s = gLearned.shapes[i];
    gText += std::string(i ? "," : "") + "{\"id\":" + std::to_string(s.id) + ",\"name\":\"" + s.name() + "\",\"pads\":" + list(s.pads) + ",\"holes\":" + list(s.holes) + ",\"around\":" + list(s.around) + "}";
  }
  gText += "]}";
  return gText.c_str();
}

// the sound worker's half
API(room) double* room(int n) { gWire.assign((size_t)n, 0); return gWire.data(); }
API(take) int take() {  // the numbers of wire(): play with them from now on
  const Learned l = fromWire();
  if (!gAdapt.bias()) { gAdapt.load(&gSong, gVary); gAdapt.set({true, false, true, false}); }
  for (auto& k : l.links) gAdapt.hold(k.pad, false);
  gStage.bias(gAdapt.bias().get(), true);
  auto next = Set::make(gStems, gSong, l, gVary, gCols, gRows);
  if (!next) return 0;
  if (gStarted) gStage.swap(next.get());
  gOld = std::move(gSet); gSet = std::move(next);
  return 1;
}
API(start) void start() { if (gSet) gStage.start(gSet.get()), gStarted = true; gAdapt.start(); }
API(hold) int hold(int pad) { gAdapt.hold(pad, !gAdapt.held(pad)); return gAdapt.held(pad); }
API(held) int held(int pad) { return gAdapt.held(pad); }
API(homing) int homing() { return gStage.homing(); }
API(fader) void fader(double song, double you) { gStage.fader((float)song, (float)you); }
API(band) void band(int on) { gStage.band(on != 0); }
API(rescue) void rescue(int on) { gStage.rescue(on != 0); }
API(strict) void strict(int on) { gStage.strict(on != 0); }
API(reach) void reach(double x) { gStage.reach((float)x); }
API(hit) float* hit(int pad, int at, float vel) {  // vel 0..1, the middle is the original
  const auto s = gStage.hit(pad, at, 0, vel);
  gAdapt.hit({}, pad, s.beat, gStage.bpm(), s.kind, s.slice, s.vary, vel, s.base);
  gSaid[0] = (float)s.kind; gSaid[1] = (float)s.slice; gSaid[2] = (float)s.vary;
  return gSaid;
}
API(beatNow) double beatNow() { return gStage.beat(); }
API(bpmNow) double bpmNow() { return gStage.bpm(); }
API(render) void render(int n) { for (int i = 0; i < n; ++i) gL[i] = gR[i] = 0; gStage.render(gL, gR, n); }
API(out) float* out(int right) { return right ? gR : gL; }
