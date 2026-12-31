// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: music and sound to picture, headless (docs/native-ui/video.md): the sums behind it (fit.h, score.h), the mix
// put into a film (mix_in.h), and the whole way in the app: add a film, its cuts, moments, tempo, sounds, a new cut, export.
//   fortuan_native_video_test --out DIR [--engine] [--film FILE]   (the films are made with ffmpeg; without it only the sums)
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
#include "files/files.h"
#include "frame/frame.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "song/engine.h"
#include "song/song.h"
#include "song/shape.h"
#include "video/film_row.h"
#include "video/fit.h"
#include "video/mix_in.h"
#include "video/picture.h"
#include "video/scorer.h"
#include "video/steps.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::video;
using fm::Value;
using song::Song;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
bool is(double a, double b, double e = 1e-4) { return std::fabs(a - b) <= e; }
std::string gOut, gFilm;
bool gEngine = false, gFfmpeg = false;
bool sh(const std::string& c) { return std::system((c + " >/dev/null 2>&1").c_str()) == 0; }

struct TestHost : Host {
  std::string clip, dir, pick;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string& s) override { clip = s; }
  std::string clipboardText() override { return clip; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { if (pick.empty()) done({}); else done({pick}); }
  void saveFileDialog(const std::string& s, std::function<void(std::string)> done) override { done(dir + "/" + fs::path(s).filename().string()); }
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
  Song* S = nullptr;
  Scorer* V = nullptr;
  std::string dir;
  double now = 0;
  int W = 1440, H = 900;
  explicit Rig(const std::string& d) : dir(d) {
    fs::create_directories(d + "/settings");
    host.dir = d + "/settings";
    app = std::make_unique<AppCore>(host, 50, false);
    surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
    app->showArrangement(true);
    A = app->arrangement();
    V = app->video();
  }
  void fresh() {
    std::string notes;
    for (int i = 0; i < 64; ++i) { char t[96]; std::snprintf(t, sizeof t, "%s{\"s\":%.2f,\"l\":0.4,\"p\":%d,\"v\":0.8}", i ? "," : "", i * .5, 48 + (i * 7) % 24); notes += t; }
    const std::string text = R"({"bpm":120,"tracks":[
      {"id":"t1","kind":"inst","name":"Strings","color":"#4cc9f0","vol":0.8,"pan":0,"fx":[],"clips":[{"id":"n1","name":"Theme","start":0,"len":32,"off":0,"notes":[)" + notes + R"(]}]},
      {"id":"t2","kind":"audio","name":"Drums","color":"#f72585","vol":0.8,"pan":0,"fx":[],"clips":[{"id":"a1","name":"Hit","buf":"b1","start":8,"len":4,"off":0,"dur":2}]},
      {"id":"t3","kind":"audio","name":"Doors","color":"#ff9a45","film":true,"vol":0.8,"pan":0,"fx":[],"clips":[{"id":"f1","name":"Door","buf":"b1","start":12,"len":2,"off":1,"dur":2}]}]})";
    Value v;
    std::string err;
    if (!fm::json::read(text, v, err)) { check(false, "the test song reads: " + err); return; }
    app->ui().closeLayersAbove(nullptr);
    auto s = std::make_unique<Song>();
    s->openValue(v, "Trailer music");
    s->writeAudio(dir + "/audio", err);
    std::vector<float> x(48000 * 2);
    for (size_t i = 0; i < x.size(); ++i) x[i] = 0.4f * (float)std::sin(i * 0.03) * std::exp(-(float)(i % 24000) / 6000);
    if (s->addAudioAs("b1", x, x, 48000, err).empty()) check(false, "the test audio: " + err);
    A->openSong(std::move(s));
    S = A->song();
    settle();
  }
  void frame(double dt = 1 / 60.0) {
    now += dt;
    app->engineReady();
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
    for (int i = 0; i < 40; ++i) { frame(); std::this_thread::sleep_for(std::chrono::milliseconds(15)); }  // the film's threads
    app->draw(surf->getCanvas(), W, H, 1, now, true);
    SkPixmap pm;
    surf->peekPixels(&pm);
    SkFILEWStream f((gOut + "/" + name + ".png").c_str());
    SkPngEncoder::Encode(&f, pm, {});
  }
  static ui::View* find(ui::View* v, const std::string& t) {
    if (v->hidden()) return nullptr;
    if (v->describe() == t) return v;
    for (auto& k : v->children()) if (ui::View* f = find(k.get(), t)) return f;
    return nullptr;
  }
  ui::View* findTop(const std::string& t) {
    auto ls = app->ui().layers();
    for (auto it = ls.rbegin(); it != ls.rend(); ++it) if (ui::View* f = find(*it, t)) return f;
    return find(app->ui().root(), t);
  }
  void at(PointerEvent::Kind k, float x, float y, int button = 0, int clicks = 1) { app->pointer({k, x, y, button, clicks, 0}); }
  void clickAt(float x, float y, int button = 0) { for (auto k : {PointerEvent::Move, PointerEvent::Down, PointerEvent::Up}) at(k, x, y, button); settle(.1); }
  bool click(const std::string& t, int button = 0) {
    ui::View* v = findTop(t);
    if (!v) { check(false, "no \"" + t + "\" to click"); return false; }
    const SkRect r = v->winRect();
    clickAt(r.centerX(), r.centerY(), button);
    return true;
  }
  void step(Step s) {
    const SkRect r = static_cast<Steps*>(A->filmBar->children()[0].get())->stepRect((int)s);
    if (V->step != s || !V->tools) clickAt(r.centerX(), r.centerY());
  }
  double sec(const char* id) {  // where a clip starts, in the song's seconds
    int t, c;
    return S->findClip(id, t, c) ? S->tempo.secOf(S->tracks[(size_t)t].clips[(size_t)c].start) : -1;
  }
  double secs(const char* id) {
    int t, c;
    if (!S->findClip(id, t, c)) return -1;
    const song::Clip& k = S->tracks[(size_t)t].clips[(size_t)c];
    return S->tempo.span(k.start, k.start + k.len);
  }
};

void sums() {
  std::printf("\n-- the sums\n");
  FitAsk q;
  for (double b : {8, 24, 40, 56, 60}) q.hits.push_back({b * 60 / 128.0, true});
  q.hits.push_back({9.11, false});
  const auto rows = fitTempos(q);
  check(!rows.empty() && rows[0].land == 5 && rows[0].musts == 5, "a tempo is found on which all five musts land");
  check(!rows.empty() && std::any_of(rows.begin(), rows.end(), [](const FitRow& r) { return std::fabs(r.bpm - 128) < 1; }), "128 is among them");
  { FitAsk one; one.hits = {{6.32, true}}; one.now = 128; const auto L = fitTempos(one); check(!L.empty() && L[0].land == 1 && std::fabs(L[0].bpm - 128) < 6, "of tempos that fit as well, the one closest to the song's comes first"); }
  q.hits[2].sec += 0.12;
  const Bend b = bendTempo(q, 128);
  song::TempoMap m;
  m.set(b.pts[0].bpm, false, std::vector<song::TempoPt>(b.pts.begin() + 1, b.pts.end()));
  bool ok = true;
  for (const Hit& h : q.hits) if (h.must) ok &= is(m.beatOf(h.sec), std::round(m.beatOf(h.sec)), 0.02);
  check(ok && b.missed == 0 && b.worst < 0.061, "bent a little, every must falls on its beat");
  Score s;
  s.on = true; s.path = "/a/b.mov"; s.name = "b.mov"; s.at = 1.5; s.dur = 30; s.fps = 24; s.tc = 3600; s.w = 1920; s.h = 804; s.lufs = -23;
  s.cuts = {4, 9.5};
  s.moments = {{newId(), "Door", Kind::Action, 9.5, 0, true}, {newId(), "", Kind::Silence, 4, 1.5, false}};
  s.needs = {{newId(), "Wind", Sound::Ambience, 0, 4, true}};
  s.mood = {{0, .2}, {10, .9}};
  s.sort();
  s.room = false;
  const Score r = Score::of(s.value());
  check(!r.room && Score::of(Score{}.value()).room, "no room for speech is kept too");
  check(r.on && r.path == s.path && r.at == 1.5 && r.lufs == -23 && r.moments.size() == 2 && r.moments[0].kind == Kind::Silence && r.moments[0].len == 1.5 && r.moments[1].must && r.moments[1].name == "Door" &&
            r.needs.size() == 1 && r.needs[0].done && r.cuts == s.cuts && r.mood.size() == 2, "what the song keeps reads back the same");
  check(r.clock(12 + 8 / 24.0) == "01:00:12:08", "the film's own time code: " + r.clock(12 + 8 / 24.0));
  check(is(r.shotStart(5), 4) && is(r.shotEnd(5), 9.5) && is(r.moodAt(5), .55), "shots and the mood between two points");
}

void song_(Rig& R) {
  std::printf("\n-- tracks that stay with the film\n");
  R.fresh();
  const double door = R.sec("f1"), hit = R.sec("a1"), dl = R.secs("f1"), hl = R.secs("a1");
  R.S->setTempoMap({song::TempoPt{0, 90, false, 0}, song::TempoPt{8, 140, false, 0}}, false, "x");
  R.A->edited(true);
  check(is(R.sec("f1"), door, 1e-3) && is(R.secs("f1"), dl, 1e-3), "a door keeps its second and its length through a change of tempo");
  check(!is(R.sec("a1"), hit, 1e-2), "the drums move with the beats");
  (void)hl;
  R.S->undo();
  R.S->setBpm(77);
  check(is(R.sec("f1"), door, 1e-3), "also when the tempo is typed in");
  R.S->undo();
  check(is(R.sec("f1"), door, 1e-6) && is(R.sec("a1"), hit, 1e-6), "undo puts it all back");
}

// what the engine is told about a track's volume at a second of the song, as a gain beside its own (1 = no change)
double heard(Rig& R, const char* id, double sec, song::Song::AutoArgs a = {}) {
  Value L;
  std::string err;
  if (!fm::json::read(R.S->autoListJson(a), L, err)) return -1;
  for (size_t i = 0; i < L.size(); ++i) {
    const Value e = L.at(i);
    if (std::string(e.get("n").isStr() ? e.get("n").str() : "") != id || std::string(e.get("k").isStr() ? e.get("k").str() : "") != "vol") continue;
    const Value P = e.get("pts"), M = e.get("map");
    std::vector<song::Pt> pts;
    for (size_t k = 0; k + 2 < P.size(); k += 3) { song::Pt p; p.b = P.at(k).num(); p.v = P.at(k + 1).num(); p.c = P.at(k + 2).num(); pts.push_back(p); }
    const double y = song::ptsAt(pts, R.S->tempo.beatOf(sec), 0) * (double)(M.size() - 1);
    const size_t j = std::min(M.size() - 2, (size_t)y);
    return (M.at(j).num() + (M.at(j + 1).num() - M.at(j).num()) * (y - (double)j)) / 0.8;
  }
  return 1;
}

Value volLine(const std::vector<std::pair<double, double>>& dots) {  // a volume line on the first track
  std::vector<song::Pt> pts;
  for (const auto& [b, v] : dots) { song::Pt p; p.b = b; p.v = v; pts.push_back(p); }
  fm::ObjBuilder o;
  o.set(fm::key("t:t1:vol"), song::ptsValue(pts));
  return o.build();
}
std::string tracksText(Rig& R) {  // no lanes and an empty list of lanes are the same
  std::string t = fm::json::toText(R.S->value().get("tracks"));
  for (size_t at; (at = t.find(",\"lanes\":[]")) != std::string::npos;) t.erase(at, 11);
  return t;
}

void takes(Rig& R) {
  std::printf("\n-- takes: other music for the same film\n");
  R.fresh();
  const std::string was = tracksText(R);
  const double door = R.sec("f1");
  check(R.S->take() == 0 && !R.S->takeUsed(1), "a song is in take A");
  check(R.S->useTake(1) && R.S->take() == 1 && R.S->tracks[0].clips.size() == 1 && R.S->tracks[0].clips[0].id != "n1", "B begins as a copy, with clips of its own");
  R.S->setBpm(93);
  R.S->deleteClips({R.S->tracks[1].clips[0].id});
  R.S->setSongKey("pauto", volLine({{0, .5}}), "x");
  R.A->edited(true);
  check(is(R.sec("f1"), door, 1e-3) && R.S->tracks[1].clips.empty(), "its tempo and clips are changed, the door stays with the film");
  const size_t steps = R.S->history().undoSteps().size();
  check(R.S->useTake(0) && R.S->history().undoSteps().size() == steps + 1, "back to A is one step");
  check(tracksText(R) == was && is(R.S->bpm, 120) && !R.S->pauto.count("t:t1:vol"), "A is as it was, to the letter");
  check(R.S->useTake(1) && is(R.S->bpm, 93) && R.S->tracks[1].clips.empty() && R.S->pauto.count("t:t1:vol") && is(R.sec("f1"), door, 1e-3), "and B as it was left");
  // saved in B, opened again: A's clips and the sound only they use are still there
  std::string err;
  const std::string file = R.dir + "/takes.421";
  check(R.S->save(file, err), "saved " + err);
  auto s = std::make_unique<Song>();
  check(s->open(file, err) && s->take() == 1 && is(s->bpm, 93), "it opens in B " + err);
  check(s->useTake(0) && is(s->bpm, 120) && s->tracks[1].clips.size() == 1 && s->tracks[1].clips[0].id == "a1", "A comes back from the file");
  check(s->dropTake(1) && !s->takeUsed(1) && !s->dropTake(0), "a waiting take can be emptied");
  while (R.S->history().undoSteps().size()) R.S->undo();
  check(tracksText(R) == was && R.S->take() == 0, "undo takes all of it back");
}

void speech(Rig& R) {
  std::printf("\n-- room for speech\n");
  R.fresh();
  const std::string before = R.S->autoListJson();
  Score sc;
  sc.on = true; sc.dur = 16; sc.at = 1; sc.path = "x.mp4";
  sc.needs = {{"n1", "", Sound::Speech, 4, 6, false}, {"n2", "", Sound::Speech, 6.4, 8, false}, {"n3", "", Sound::Effect, 10, 12, false}};
  keep(*R.S, sc, "x");
  const double down = std::pow(10, -4 / 20.0);
  check(is(heard(R, "t1", 3), 1, .01) && is(heard(R, "t1", 6), down, .01) && is(heard(R, "t1", 7.2), down, .01) && is(heard(R, "t1", 9.8), 1, .01) && is(heard(R, "t1", 12), 1, .01), "music goes down 4 dB under speech, and stays down over a short gap");
  check(is(heard(R, "t3", 6), 1, .01), "what stays with the film does not");
  { song::Song::AutoArgs a; a.only = {"t1"}; a.sections = false; check(is(heard(R, "t1", 6, a), 1, .01), "a track that is bounced has none, or it would come twice"); }
  R.S->setSongKey("pauto", volLine({{0, song::gainPos(.4)}, {40, song::gainPos(.4)}}), "x");
  check(is(heard(R, "t1", 3), .5, .01) && is(heard(R, "t1", 6), .5 * down, .01), "a volume line keeps its shape and goes down with it");
  R.S->undo();
  sc.room = false;
  keep(*R.S, sc, "x");
  check(R.S->autoListJson() == before, "switched off, nothing of it is left");
}

void app_(Rig& R) {
  std::printf("\n-- the way through, in the app\n");
  R.fresh();
  Scorer& V = *R.V;
  const std::string film = R.dir + "/film.mp4", next = R.dir + "/film2.mp4";
  check(R.A->filmBar->hidden() && R.A->filmRow->hidden(), "nothing of it is seen in a song without a film");
  R.app->frame().cmds.run("video.show");
  R.settle();
  check(!R.A->filmBar->hidden() && R.findTop("Add film…"), "the steps open and ask for a film");
  R.shot("0-empty");
  R.click("Practice film");
  check(V.sc.on && Scorer::practiceFilm(V.sc.path) && V.sc.cuts.size() == 3 && !V.missing(), "the practice film is in the song at once");
  check(R.until([&] { return V.film() && V.film()->ready(); }) && is(V.film()->info().dur, V.sc.dur, .05) && is(V.film()->info().fps, V.sc.fps) && V.film()->info().sound, "and what is written about it is so");
  R.S->undo();
  R.A->edited(true);
  R.settle(.1);
  check(!V.sc.on && R.findTop("Practice film"), "undo takes it away");
  R.host.pick = film;
  R.click("Add film…");
  check(R.until([&] { return V.sc.on; }), "the film is in the song");
  check(is(V.sc.dur, 24, .1) && V.sc.w == 640 && V.sc.sound && is(V.sc.fps, 25), "with its length, size and speed");
  check(R.until([&] { return V.sc.cuts.size() == 7; }), "its seven cuts are found: " + std::to_string(V.sc.cuts.size()));
  bool ok = V.sc.cuts.size() == 7;
  for (size_t i = 0; ok && i < 7; ++i) ok = is(V.sc.cuts[i], 3.0 * (i + 1), .021);
  check(ok, "each on its frame");
  check(V.pictureShown() && !R.A->filmRow->hidden(), "the picture and the strip are there");
  R.shot("1-film");

  {  // it runs with the song: how far the picture is behind the sound
    R.A->play(0);
    double worst = 0, last = -1;
    int seen = 0, n = 0;
    R.until([&] {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      const double at = V.film()->shownAt();
      if (at != last) { last = at; ++seen; }
      if (V.now() > 0.5) { worst = std::max(worst, V.now() - at); ++n; }
      return V.now() > 4;
    }, 30);
    R.A->stop();
    std::printf("     %d frames shown in 4 s, the latest %.0f ms late\n", seen, worst * 1000);
    check(n > 20 && seen > 40 && worst < 0.2, "the picture runs with the song");
    R.settle();
  }
  R.step(Step::Moments);
  check(R.findTop("Add here") != nullptr, "Moments shows its tools");
  R.A->locate(R.S->tempo.beatOf(6.0));
  R.settle(.1);
  R.click("Action");
  check(V.sc.moments.size() == 1 && is(V.sc.moments[0].s, 6, .05), "a moment at the playhead");
  R.click("Must land");
  check(V.sc.moments.size() == 1 && V.sc.moments[0].must, "it must land");
  R.shot("2-moment");
  const Moment m0 = V.sc.moments[0];
  // a drag of its flag, by one second and onto a frame
  SkRect f = R.A->filmRow->flagAt(0).makeOffset(R.A->filmRow->winRect().left(), R.A->filmRow->winRect().top());
  const float dx = R.A->filmRow->xOf(m0.s + 1.5) - R.A->filmRow->xOf(m0.s), y = f.centerY();
  R.at(PointerEvent::Move, f.centerX(), y); R.at(PointerEvent::Down, f.centerX(), y); R.at(PointerEvent::Move, f.centerX() + dx / 2, y); R.at(PointerEvent::Move, f.centerX() + dx, y); R.at(PointerEvent::Up, f.centerX() + dx, y);
  R.settle(.1);
  check(is(V.sc.moments[0].s, 7.5, .06) && is(V.sc.frame(V.sc.moments[0].s), V.sc.moments[0].s), "dragged along the film: " + std::to_string(V.sc.moments[0].s));
  R.S->undo(); R.A->edited(false); R.settle(.1);
  check(V.sc.moments.size() == 1 && is(V.sc.moments[0].s, m0.s), "undo takes it back");
  V.addMoment(Kind::Title, 12, true);
  V.addMoment(Kind::Feeling, 15, true);
  V.addMoment(Kind::Silence, 18, false);
  V.addMoment(Kind::Speech, 20.3, false);
  V.pick("");
  R.settle(.1);
  R.click("Mood line");
  check(V.drawMood, "the mood line can be drawn");
  V.sc.mood = {{0, .2}, {6, .35}, {12, .8}, {18, .1}, {21, 1}, {24, .6}};
  V.write("Mood");
  R.shot("3-mood");
  R.step(Step::Tempo);
  check(!V.fits.empty() && V.fits[0].land == 3, "Tempo finds tempos on which the three musts land");
  check(V.state(Step::Tempo) != StepState::Todo && !V.count(Step::Tempo).empty(), "the step says how it stands");
  R.shot("4-tempo");
  { const auto* E = static_cast<Steps*>(R.A->filmBar->children()[0].get())->each(); const SkRect w = E->winRect(), q = E->cellRect(1); check(E->shown().size() == 5, "every moment says how it lands"); R.clickAt(w.left() + q.left() + 40, w.top() + q.centerY()); check(V.picked == V.sc.moments[1].id && is(V.now(), V.sc.moments[1].s, .01), "a click goes there"); V.pick(""); R.settle(.1); }
  const double door = R.sec("f1");
  const double want = V.fits[1].bpm;
  { const SkRect l = static_cast<Steps*>(R.A->filmBar->children()[0].get())->list()->winRect(); const SkRect q = static_cast<Steps*>(R.A->filmBar->children()[0].get())->list()->chip(1); R.clickAt(l.left() + q.centerX(), l.top() + q.centerY()); }
  check(is(R.S->bpm, want, 1e-6) && !R.S->tempo.on(), "a click takes the second");
  check(is(R.sec("f1"), door, 1e-3), "the door stays where it was in the film");
  R.S->setBpm(120); R.A->edited(true); R.settle(.1);
  V.setMoment([&] { Moment m = V.sc.moments[2]; m.s = 15.08; return m; }(), "x");
  R.click("Bend so musts land");
  ok = true;
  for (const Moment& m : V.sc.moments) if (m.must) ok &= std::fabs(V.offBeat(m)) < 2;
  check(ok && V.state(Step::Tempo) == StepState::Done, "bent, all of them land to the millisecond");
  R.shot("5-bent");
  R.click("Straight");
  check(!R.S->tempo.on(), "Straight takes the bends out");

  R.step(Step::Sounds);
  R.A->locate(R.S->tempo.beatOf(7));
  R.settle(.1);
  R.click("Foley");
  check(V.sc.needs.size() == 1 && is(V.sc.needs[0].a, 6, .021) && is(V.sc.needs[0].b, 9, .021), "a sound for the whole shot");
  V.pick("");
  V.addNeed(Sound::Ambience, 0, 12); V.addNeed(Sound::Effect, 12, 12.6); V.addNeed(Sound::Music, 0, 18); V.addNeed(Sound::Speech, 20.3, 22);
  { Need n = V.sc.needs[0]; n.done = true; n.name = "Wind"; V.setNeed(n, "x"); }
  V.pick("");
  R.settle(.1);
  const size_t tracks = R.S->tracks.size();
  R.click("Make tracks");
  check(R.S->tracks.size() == tracks + 4 && R.S->tracks.back().film, "a track for each kind, staying with the film");
  check(V.count(Step::Sounds) == "1/5" && V.state(Step::Sounds) == StepState::Asks, "one of five is done");
  R.shot("6-sounds");
  V.riser(V.sc.moments[1].id, 8);
  { double end = -1; for (auto& t : R.S->tracks) if (t.name == "Risers") for (auto& c : t.clips) end = R.S->tempo.secOf(c.start + c.len); check(is(end, 12, .01), "a riser ends on the title: " + std::to_string(end)); }
  { const double at = V.sc.moments[1].s; V.go(at - 1); R.settle(.1); const Moment* m = nullptr; check(is(V.picture()->screen()->ring(&m), .5, .05) && m && m->id == V.sc.moments[1].id, "a second before a moment its ring is half full"); R.shot("6b-ring"); }
  check(R.until([&] { return V.film()->wave() && V.film()->wave()->size() > 2300; }), "the film's sound is read for its wave");
  { const double bpm = R.S->bpm; R.click("B"); check(V.take() == 1, "B in the picture's title"); R.S->setBpm(100); R.A->edited(true); V.go(10); R.settle(.1); R.click("A"); check(V.take() == 0 && is(R.S->bpm, bpm) && is(V.now(), 10, .01), "A again, and the film stays where it was"); }
  R.step(Step::Film);
  R.click("Add film's sound");
  check(R.until([&] { return std::any_of(R.S->tracks.begin(), R.S->tracks.end(), [](const song::Track& t) { return t.name == "Film sound" && t.film && t.clips.size() == 1; }); }), "the film's own sound is on a track");
  R.step(Step::Level);
  R.click("TV");
  check(V.sc.lufs == -23, "television's loudness is set");
  R.shot("7-level");
  const std::string cues = V.cueText();
  check(cues.find("Theme") != std::string::npos && cues.find("Door\t") == std::string::npos && cues.find("Title, must land") != std::string::npos, "the cue sheet lists the music, not the sounds");

  if (gEngine) {
    R.step(Step::Export);
    R.click("Put mix into film…");
    check(V.exporting(), "the export runs");
    R.shot("8-export");
    check(R.until([&] { return !V.exporting(); }, 90), "and ends");
    const std::string out = R.host.dir + "/film with music.mov";
    const std::string probe = R.dir + "/probe.txt";
    sh("true");
    std::system(("ffprobe -v error -show_entries stream=codec_name,duration -of csv=p=0 '" + out + "' > '" + probe + "' 2>&1").c_str());
    std::ifstream in(probe); std::string t((std::istreambuf_iterator<char>(in)), {});
    check(t.find("h264") != std::string::npos && t.find("pcm_s24") != std::string::npos, "a film with the same picture and the new sound: " + t);
    std::system(("ffmpeg -hide_banner -i '" + out + "' -af ebur128 -vn -f null - 2>&1 | grep 'I:' | tail -1 > '" + probe + "'").c_str());
    std::ifstream in2(probe); std::string l((std::istreambuf_iterator<char>(in2)), {});
    const size_t p = l.find("I:");
    check(p != std::string::npos && std::fabs(std::atof(l.c_str() + p + 2) + 23) < 0.7, "at -23 LUFS: " + l);
  }
  // a new cut: the third shot is gone, one new stands before the last
  R.host.pick = next;
  const double title = 12;
  R.app->frame().cmds.run("video.newCut");
  check(V.comparing(), "a new cut is compared");
  check(R.until([&] { return R.findTop("Take new cut") != nullptr; }, 40), "it says what moved");
  R.shot("9-new-cut");
  R.click("Take new cut");
  R.until([&] { return V.film() && V.film()->ready(); });
  auto kindAt = [&](Kind k) { for (auto& m : V.sc.moments) if (m.kind == k) return m.s; return -1.0; };
  check(is(kindAt(Kind::Title), title - 3, .05), "the title moved three seconds earlier with its shot: " + std::to_string(kindAt(Kind::Title)));
  check(kindAt(Kind::Action) < 0, "the moment in the shot that is gone is gone");
  check(V.sc.path == next && V.sc.cuts.size() == 7, "the new film stands there");
  R.settle();
  R.shot("10-after");
  R.S->undo(); R.A->edited(true); R.settle();
  check(V.sc.path == film && is(kindAt(Kind::Title), 12), "one undo brings the old cut back");
  // saved and opened
  const Value v = R.S->value();
  auto s = std::make_unique<Song>();
  s->openValue(v, "again");
  R.A->openSong(std::move(s));
  R.S = R.A->song();
  R.settle();
  check(V.sc.on && V.sc.moments.size() == 5 && V.film(), "the song opens again with its film");
  fs::rename(film, film + ".away");
  { auto z = std::make_unique<Song>(); z->openValue(fm::objWith(v, fm::key("video"), Value()), "none"); R.A->openSong(std::move(z)); R.settle(); }
  check(!V.sc.on && R.A->filmRow->hidden(), "a song without a film shows no strip");
  { auto z = std::make_unique<Song>(); z->openValue(v, "lost"); R.A->openSong(std::move(z)); R.S = R.A->song(); R.settle(); }
  check(V.missing() && V.sc.moments.size() == 5, "a film that is not there keeps its moments");
  R.step(Step::Film);
  check(R.findTop("Find film…") != nullptr, "and can be found");
  R.shot("11-missing");
  fs::rename(film + ".away", film);
  V.close(); R.settle();
  check(!V.sc.on, "Remove film from song");
}

void pictures(Rig& R) {  // a real film, for looking at
  R.fresh();
  Scorer& V = *R.V;
  V.open(gFilm);
  R.until([&] { return V.sc.on && V.film() && V.film()->ready(); });
  R.until([&] { return V.film()->cutsProgress() >= 1; }, 60);
  std::printf("cuts %zu, %.2f s\n", V.sc.cuts.size(), V.sc.dur);
  R.settle();
  const double D = V.sc.dur;
  R.settle();
  R.shot("film-1");
  auto cut = [&](size_t i) { return V.sc.cuts.empty() ? D * (double)(i + 1) / 8 : V.sc.cuts[std::min(i, V.sc.cuts.size() - 1)]; };
  V.addMoment(Kind::Feeling, cut(0), true); V.addMoment(Kind::Action, cut(1), true); V.addMoment(Kind::Speech, cut(2) + .4, false); V.addMoment(Kind::Silence, cut(3) - .8, false); V.addMoment(Kind::Title, cut(4), true);
  V.sc.mood = {{0, .15}, {cut(1), .5}, {cut(3) - .8, .85}, {cut(3), .1}, {cut(4), 1}, {D, .5}};
  V.write("x");
  V.setStep(Step::Moments);
  V.pick(V.sc.moments[1].id);
  V.go(cut(1) - .5);
  R.shot("film-2");
  V.pick("");
  V.setStep(Step::Tempo); V.search();
  if (!V.fits.empty()) V.take(V.fits[0].bpm);
  R.shot("film-3");
  V.setStep(Step::Sounds);
  V.addNeed(Sound::Ambience, 0, cut(2)); V.addNeed(Sound::Foley, cut(0), cut(1)); V.addNeed(Sound::Effect, cut(1), cut(1) + .6); V.addNeed(Sound::Speech, cut(2) + .4, cut(3)); V.addNeed(Sound::Music, 0, D);
  V.pick("");
  R.shot("film-4");
}

void films(const std::string& dir) {  // eight shots of three seconds, unlike each other, with a tone
  const char* src[] = {"testsrc2=s=640x360:r=25", "color=c=0x203050:s=640x360:r=25", "mandelbrot=s=640x360:r=25", "color=c=0xc06020:s=640x360:r=25",
                       "smptebars=s=640x360:r=25", "color=c=0xe8e8e0:s=640x360:r=25", "rgbtestsrc=s=640x360:r=25", "color=c=0x104018:s=640x360:r=25", "yuvtestsrc=s=640x360:r=25"};
  auto make = [&](const std::string& out, const std::vector<int>& list) {
    std::string in, f;
    for (size_t i = 0; i < list.size(); ++i) { in += " -f lavfi -t 3 -i '" + std::string(src[list[i]]) + "'"; f += "[" + std::to_string(i) + ":v]format=yuv420p,setsar=1[v" + std::to_string(i) + "];"; }
    for (size_t i = 0; i < list.size(); ++i) f += "[v" + std::to_string(i) + "]";
    const std::string n = std::to_string(list.size());
    gFfmpeg = sh("ffmpeg -y -v error" + in + " -f lavfi -t " + std::to_string(list.size() * 3) + " -i sine=f=330:r=48000 -filter_complex \"" + f + "concat=n=" + n + ":v=1:a=0[v]\" -map '[v]' -map " + n + ":a -c:v libx264 -preset veryfast -pix_fmt yuv420p -c:a aac '" + out + "'");
  };
  make(dir + "/film.mp4", {0, 1, 2, 3, 4, 5, 6, 7});
  if (gFfmpeg) make(dir + "/film2.mp4", {0, 1, 3, 4, 5, 6, 8, 7});
}
}  // namespace

int main(int argc, char** argv) {
  gOut = "video-out";
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--out" && i + 1 < argc) gOut = argv[++i];
    else if (std::string(argv[i]) == "--film" && i + 1 < argc) gFilm = argv[++i];
    else if (std::string(argv[i]) == "--engine") gEngine = true;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  fs::create_directories(gOut);
  gOut = fs::absolute(gOut).string();
  const std::string dir = gOut + "/work";
  fs::create_directories(dir);
#ifdef FN_ENGINE
  if (gEngine) song::useThalamus(argv[0]);
#else
  if (gEngine) check(false, "--engine needs a build with FN_ENGINE");
#endif
  if (gFilm.empty()) {
    sums();
    films(dir);
    Rig R(dir);
    song_(R);
    takes(R);
    speech(R);
    if (gFfmpeg) app_(R);
    else std::printf("no ffmpeg here: the part with a film is left out\n");
  } else {
    Rig R(dir);
    pictures(R);
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
  std::printf("\n%d of %d checks passed\n", gChecks - gFails, gChecks);
  return gFails ? 1 : 0;
}
