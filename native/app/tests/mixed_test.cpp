// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: tracks that hold notes and audio side by side (docs/native-ui/arrangement.md "Notes and audio on one track"):
// the song model, what the engine is sent, songs from before, drags and drops, the way to an instrument.
//   fortuan_native_mixed_test --out DIR      (exit 0 = every check passed)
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
#include "core/app_core.h"
#include "devices/catalog.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "midiwin/sinks.h"
#include "pf421.h"
#include "platform/fontmgr.h"
#include "scene.h"

namespace fs = std::filesystem;
using namespace fn;
using fm::Value;
using T = ui::ArrangeScreen::Tool;

namespace {
int gFails = 0;
std::string gOut;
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
    s->openValue(v, "mixed test " + std::to_string(++songs));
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
};

Value read(const std::string& t) { Value v; std::string e; if (!fm::json::read(t, v, e)) check(false, "reads: " + e); return v; }
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o, fm::key(k), std::move(v)); }
std::string str(const Value& v) { return fm::json::toText(v); }
bool muted(const Value& c) { return fm::scene::truthy(c.get("mute")); }

// a song with an audio clip on the track with an instrument
Value stray(bool mark) {
  Value v = read(R"({"bpm":120,"tracks":[{"id":"k","kind":"inst","name":"Keys","vol":0.8,"pan":0,"fx":[],"clips":[
    {"id":"n","name":"N","start":0,"len":4,"off":0,"notes":[{"s":0,"l":1,"p":60,"v":0.8}]},
    {"id":"a","name":"A","buf":"b1","start":2,"len":2,"off":0,"dur":4}],
    "tv":{"cur":"v1","list":[{"id":"v2","name":"2","clips":[{"id":"a2","name":"A","buf":"b1","start":2,"len":2,"off":0,"dur":4}]}]}},
    {"id":"w","kind":"audio","name":"Wave","vol":0.8,"pan":0,"fx":[],"clips":[{"id":"w1","name":"W","buf":"b1","start":0,"len":4,"off":0,"dur":4}]}]})");
  Value T = v.get("tracks");
  v = with(v, "tracks", fm::makeArr({with(T.at(0), "inst", dev::newInst(*dev::Catalog::get().inst("pluck"))), T.at(1)}));
  return mark ? with(v, "mixed", Value::num(1)) : v;
}
bool openIn(song::Song& s, const Value& v, const std::string& dir) {
  std::string err;
  s.openValue(v, "x");
  s.writeAudio(dir, err);
  const std::vector<float> x(4 * 48000, .2f);
  return !s.addAudioAs("b1", x, x, 48000, err).empty();
}

void testOldSongs(const std::string& dir) {
  song::Song s, clean;
  check(openIn(s, stray(false), dir + "/a1") && openIn(clean, with(stray(false), "mixed", Value::num(1)), dir + "/a1b"), "Old song: opens");
  const Value t = s.value().get("tracks").at(0);
  check(muted(t.get("clips").at(1)) && !muted(t.get("clips").at(0)) && muted(t.get("tv").get("list").at(0).get("clips").at(0)), "Old song: audio that made no sound beside an instrument is muted, in its other versions too");
  check(!muted(s.value().get("tracks").at(1).get("clips").at(0)) && !s.canUndo(), "Old song: audio on an audio track is as it was, nothing to undo");
  // what plays is what played: the same scene as without that clip
  clean.deleteClips({"a"});
  check(s.sceneJson(48000, dir + "/a1") == [&] { std::string j = clean.sceneJson(48000, dir + "/a1b"); for (size_t p; (p = j.find("/a1b/")) != std::string::npos;) j.replace(p, 5, "/a1/"); return j; }(),
        "Old song: the engine is sent what it was sent before");
  std::string err;
  {
    const Value before = stray(false);
    const Value head = with(before, "bpm", Value::num(123));
    const Value after = with(before, "bpm", Value::num(126));
    fm::pf::History history;
    history.undo.push_back({before, "Tempo", 0});
    history.redo.push_back({after, "Tempo", 0});
    fm::pf::SaveInfo info;
    info.name = "Legacy undo";
    info.history = &history;
    fm::pf::PieceCache cache;
    const std::string old = dir + "/legacy-undo.421";
    song::Song reopened;
    check(fm::pf::save(old, head, Value(), nullptr, info, cache, err) && reopened.open(old, err),
          "open a pre-mixed song with stored undo and redo");
    check(reopened.undo() && reopened.bpm == 120 && muted(reopened.clipValue("a")),
          "undoing a tempo edit leaves the old instrument track's audio silent");
    check(reopened.redo() && reopened.redo() && reopened.bpm == 126 && muted(reopened.clipValue("a")),
          "redoing a stored tempo edit also leaves the old audio silent");
  }
  const std::string file = dir + "/mixed.421";
  song::Song m, again;
  openIn(m, stray(true), dir + "/a2");
  check(!muted(m.value().get("tracks").at(0).get("clips").at(1)), "New song: audio beside notes is not muted");
  check(m.saveCopy(file, err, false) && again.open(file, err) && !muted(again.value().get("tracks").at(0).get("clips").at(1)) && again.tracks[0].hasNotes() && again.tracks[0].hasAudio(),
        "New song: saved and opened again, the track holds both " + err);
}

void testEngineSide(const std::string& dir) {
  song::Song s;
  openIn(s, stray(true), dir + "/a3");
  const Value N = read(s.sceneJson(48000, dir + "/a3")).get("nodes");
  check(N.at(0).get("clips").size() == 1 && N.at(0).get("aclips").size() == 1 && N.at(0).get("inst").isObj() && N.at(1).get("aclips").size() == 1 && !N.at(1).find("clips"), "Engine: one track is sent with its notes and its audio");
  const Value L = read(s.trackClipsJson("k"));
  check(L.get("clips").size() == 1 && L.get("aclips").size() == 1, "Engine: a launch too");
  s.deleteClips({"a"});
  check(!read(s.sceneJson(48000, dir + "/a3")).get("nodes").at(0).find("aclips"), "Engine: without audio a track is sent as it always was");
  // the launcher and the ranges take either kind
  check(s.fits(0, s.tracks[1].clips[0]) && s.fits(1, s.tracks[0].clips[0]), "Song: a clip of either kind fits on either track");
  const song::RangeData d = s.copyRange({0, 4, {0}, {}});
  check(s.rangeFits(d, 1) && s.pasteRange(d, 8, 1, "Paste") && s.tracks[1].hasNotes() && s.tracks[1].hasAudio(), "Song: a range with notes lands on an audio track");
  check(s.tracks[1].wantsInstrument() && !s.tracks[0].wantsInstrument(), "Song: its notes want an instrument");
  const std::string kind = s.tracks[1].kind;
  check(s.setTrackDevices(1, "inst", dev::newInst(*dev::Catalog::get().inst("keys")), false) && kind == "audio" && s.tracks[1].kind == "inst" && s.tracks[1].inst && !s.tracks[1].wantsInstrument(),
        "Song: with an instrument it is an instrument track, its audio stays");
  s.undo();
  check(s.tracks[1].kind == "audio" && !s.tracks[1].inst, "Song: one undo step takes the instrument and the kind back");
  check(s.addScene("One").size() && s.slotFromClip("w1", s.ses.scenes[0].id, false, "k") && !s.ses.slot("k", s.ses.scenes[0].id)->midi, "Clips: an audio clip goes into a slot of an instrument track");
  check(s.newSlotClip("w", s.ses.scenes[0].id, 4), "Clips: an empty note clip goes into a slot of an audio track");
  // Song key moves the notes of a mixed track; its audio keeps its own Transpose
}

void testDrags(Rig& R) {
  R.fresh();
  song::Song* S = R.S;
  const size_t n = S->tracks.size(), st = R.steps();
  R.drag(R.x(6), R.y(1), R.x(18), R.y(0));
  const song::Clip* m = R.clip("m1");
  check(m && m->midi && m->notes.size() == 3 && S->tracks[0].clips.size() == 3 && S->tracks.size() == n && S->tracks[1].clips.empty(), "Drag: notes land on an audio track and stay notes");
  check(R.steps() == st + 1 && S->tracks[0].hasNotes() && S->tracks[0].hasAudio(), "Drag: one undo step, the track holds both");
  const SkRect b = R.A->headers()->instrumentRect(0), h = R.A->headers()->winRect();
  check(!b.isEmpty() && R.A->headers()->instrumentRect(1).isEmpty() && R.A->headers()->instrumentRect(3).isEmpty(), "Header: + Instrument on the track whose notes have none, on no other");
  R.settle(.4);
  R.shot("needs-instrument");
  R.press(h.left() + b.centerX(), h.top() + b.centerY());
  R.at(PointerEvent::Up, h.left() + b.centerX(), h.top() + b.centerY());
  R.settle();
  R.shot("pick-instrument");
  check(R.app->devicesDock()->quickWindow() != nullptr, "Header: a click on it opens the small search");
  R.tap(Key::Enter);
  R.settle();
  check(S->tracks[0].inst && S->tracks[0].kind == "inst" && R.A->headers()->instrumentRect(0).isEmpty() && S->tracks[0].clips.size() == 3, "Header: the first instrument found is on the track, the button is gone, the clips stay");
  R.shot("both");
  R.fresh();
  S = R.S;
  R.drag(R.x(2), R.y(0), R.x(14), R.y(1));
  check(R.clip("c1") && S->trackIndex("t2") == 1 && S->tracks[1].clips.size() == 2 && S->tracks[1].hasAudio() && S->tracks.size() == 4, "Drag: audio lands on an instrument track, no new track");
  const Value N = read(S->sceneJson(48000, S->audioDir())).get("nodes").at(1);
  check(N.get("aclips").size() == 1 && N.get("clips").size() == 1, "Drag: the engine plays both");
  R.tap(Key::Z, kPrimary);
  check(!S->tracks[1].hasAudio() && S->tracks[0].clips.size() == 2, "Drag: Undo brings it back");
  // a mixed block keeps its shape
  R.A->select({"c1", "m1"}, false);
  R.drag(R.x(6), R.y(1), R.x(6), R.y(2));
  check(S->tracks[2].hasNotes() && S->tracks[1].hasAudio() && S->tracks.size() == 4, "Drag: clips of both kinds move together, a track down");
}

void testMenus(Rig& R) {
  R.fresh();
  auto has = [&](int t, const std::string& l) { const auto m = R.A->trackMenuFill(t, 0, true, {}); for (auto& i : m.top) if (i.label == l) { if (i.run) i.run(); return true; } return false; };
  check(has(0, "Add MIDI clip") && R.S->tracks[0].hasNotes(), "Menu: Add MIDI clip on an audio track");
  R.tap(Key::Escape);
  R.fresh();
  midiwin::SongSink sink;
  sink.song = [&] { return R.S; };
  check(!sink.canHoldNotes(0) && sink.takesNotes(0) && sink.takesNotes(1), "Capture: notes dropped right on an audio track stay there, played ones look for an instrument");
  // Paste
  R.A->select({"m1"}, false);
  R.tap(Key::C, kPrimary);
  R.A->selectTrack(3);
  R.A->locate(40);
  R.A->paste();
  check(R.S->tracks[3].hasNotes() && R.S->tracks[3].hasAudio(), "Paste: a note clip on an audio track");
}
}  // namespace

int main(int argc, char** argv) {
  gOut = "mixed-out";
  for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--out" && i + 1 < argc) gOut = argv[++i];
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  fs::remove_all(gOut);
  fs::create_directories(gOut);
  gOut = fs::absolute(gOut).string();
  testOldSongs(gOut);
  testEngineSide(gOut);
  {
    Rig R(gOut + "/app");
    testDrags(R);
    testMenus(R);
  }
  std::printf("%s\n", gFails ? "FAILED" : "PASS");
  return gFails ? 1 : 0;
}
