// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: headless checks of Vocal's real voice, line by line (singer/lines.h, singer/keeper.h).
//   fortuan_native_singer_test --out DIR   (exit 0 = every check passed; FN_VERBOSE=1 prints all of them)
// A stand-in for the singing network everywhere: it writes a quiet tone when the test lets it. The real one is never
// downloaded or run, and there is no engine: the scene of the song and the shelf are read. The test moves the clock.
// The lines a song is cut into, their places and keys; the scene's "vn" and the set on the shelf; the queue; waiting;
// the folder that keeps what was sung; failing; an export; rest and quit; the score's rows against SoulX's own.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

#include "../engine/core/sung_shelf.h"
#include "core/text.h"
#include "core/ui/view.h"
#include "files/audio.h"
#include "files/files.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "singer/graft.h"
#include "singer/keeper.h"
#include "singer/soulx_score.h"
#include "singer/sung_file.h"
#include "song/song.h"
#include "song/vocals.h"

namespace fs = std::filesystem;
using namespace fn;
using fm::Value;
using singer::Keeper;
using singer::Line;
namespace song = fn::song;
namespace vocals = fn::song::vocals;
namespace shelf = al::shelf;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  if (!ok || std::getenv("FN_VERBOSE")) std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
bool nearly(double a, double b, double e = 1e-6) { return std::fabs(a - b) <= e; }
std::string num(double v) { return std::to_string(v); }
Value parse(const std::string& s) {
  std::string err;
  Value v;
  fm::json::read(s, v, err);
  return v;
}

// ---- the stand-in network: what was asked of it, and what the test lets it answer
// what a stand-in says it sang: the notes, or the pitch it was given, with a swing on long ones
singer::Curve sungBy(const Line& l) {
  if (!l.along.empty()) return l.along;
  singer::Curve c((size_t)(l.seconds() * 50 + 1e-6), 0);
  double t = 0;
  for (const singer::Syl& n : l.notes) {
    if (!n.word.empty())
      for (size_t f = (size_t)std::lround((t + .04) * 50); f < std::min(c.size(), (size_t)std::lround((t + n.sec) * 50)); ++f) {
        const double u = f * .02 - t;
        c[f] = n.pitch * 100 + (u > .2 ? (int)std::lround(30 * std::sin((u - .2) * 2 * 3.14159265358979 * 5.5)) : 0);
      }
    t += n.sec;
  }
  return c;
}
enum class Way { Tone, Silent, Fails };
struct Log {
  std::vector<Line> asked;
  std::vector<std::string> files;
  singer::Network::Done done;  // of the line that is sung now
  bool here = true, fast = false, ready = false, ok = false;
  std::string broken, why, id = "fake-1";
  int stops = 0, rests = 0, overlaps = 0;
  bool busy() const { return (bool)done; }
  void answer(Way way = Way::Tone) {
    if (!done) return;
    ready = true;
    ok = way != Way::Fails;
    why = ok ? "" : "it could not sing this line";
    if (!ok) return;
    const Line& l = asked.back();
    files::Pcm a;
    a.sr = 24000;
    a.L.assign((size_t)std::llround(l.seconds() * 24000), 0.f);
    double t = 0;
    for (const singer::Syl& y : l.notes) {
      if (way == Way::Tone && !y.word.empty())
        for (size_t i = (size_t)(t * 24000); i < std::min(a.L.size(), (size_t)((t + y.sec) * 24000)); ++i)
          a.L[i] = (float)(.1 * std::sqrt(2.) * std::sin(i * 2 * 3.14159265358979 * 200 / 24000));
      t += y.sec;
    }
    check(singer::writeSung(files.back(), a.L, sungBy(l)), "the stand-in writes its file");
  }
  void finish(bool good, const std::string& w) {
    auto d = std::move(done);
    done = nullptr;
    ready = false;
    if (d) d(good, w);
  }
};
struct Fake : singer::Network {
  std::shared_ptr<Log> log;
  explicit Fake(std::shared_ptr<Log> l) : log(std::move(l)) {}
  std::string id() const override { return log->id; }
  bool here() const override { return log->here; }
  bool fast() const override { return log->fast; }
  std::string broken() const override { return log->broken; }
  void sing(const Line& line, const std::string& file, Done done) override {
    if (log->done) ++log->overlaps;
    log->asked.push_back(line);
    log->files.push_back(file);
    log->done = std::move(done);
  }
  void stop() override {
    ++log->stops;
    if (log->done) log->ready = true, log->ok = false, log->why = "";
  }
  void rest() override {
    ++log->rests;
    log->finish(false, "");
  }
  void poll() override {
    if (log->ready) log->finish(log->ok, log->why);
  }
};

struct TestHost : Host {
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  std::string dir;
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

Value instOf(const Value& scene) {  // the Vocal's instrument in an engine scene
  const Value N = scene.get("nodes");
  for (size_t i = 0; i < N.size(); ++i)
    if (N.at(i).get("inst").get("preset").str() == "thrt") return N.at(i).get("inst");
  return Value();
}
Value nodeOf(const Value& scene) {
  const Value N = scene.get("nodes");
  for (size_t i = 0; i < N.size(); ++i)
    if (N.at(i).get("inst").get("preset").str() == "thrt") return N.at(i);
  return Value();
}

// ---- a window with nothing but the keeper in it, and a clock that moves when told
struct Rig {
  TestHost host;
  TextKit text{host.fm};
  ui::Window win{host, text};
  sk_sp<SkSurface> surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(64, 64, SkColorSpace::MakeSRGB()));
  double now = 1, beat = 0;
  bool playing = false, waits = false;
  int changed = 0, shows = 0;
  std::shared_ptr<Log> log = std::make_shared<Log>();
  std::string folder;
  Keeper* keeper = nullptr;
  Value inst;              // what the song handed to the keeper last
  song::TempoMap tempo;

  Rig(const std::string& f, const std::function<void(Log&)>& first = {}) : folder(f) {
    if (first) first(*log);
    win.setRoot(std::make_unique<ui::View>());
    Keeper::Host h;
    h.beat = [this] { return beat; };
    h.playing = [this] { return playing; };
    h.waits = [this] { return waits; };
    h.why = [] { return std::string("power"); };
    h.changed = [this] { ++changed; };
    h.shows = [this] { ++shows; };
    keeper = win.root()->add<Keeper>(std::make_unique<Fake>(log), folder, std::move(h));
    song::setSungLines([this](const std::string& track, const Value& i, const song::TempoMap& t, bool live) {
      inst = i;
      tempo = t;
      return keeper->dress(track, i, t, live);
    });
    frame();
  }
  ~Rig() { song::setSungLines({}); }
  void frame(double dt = 1 / 60.0) {
    now += dt;
    if (win.needsFrame(now)) win.draw(surf->getCanvas(), 64, 64, 1, now);
  }
  void run(double s, double dt = .02) { for (double t = 0; t < s - 1e-9; t += dt) frame(dt); }
  bool until(const std::function<bool()>& done, double s = 5) {
    for (double t = 0; !done(); t += .02) {
      if (t > s) return false;
      frame(.02);
    }
    return true;
  }
  bool wakes() const { return win.needsFrame(now + 1e6); }  // anything left that would draw a frame
  bool busy() { return until([&] { return log->busy(); }); }
  // one line: wait until it is asked for, answer, wait until the keeper has heard
  bool sing(Way way = Way::Tone) {
    if (!busy()) return false;
    const size_t n = log->asked.size();
    log->answer(way);
    return until([&] { return !log->busy() || log->asked.size() > n; });
  }
  void singAll() {
    for (int i = 0; i < 40 && sing(); ++i) {}
    run(.1);
  }
  // the scene of the playing song, as ArrangeScreen::reloadEngine makes it; returns "vn"
  std::string scene(const song::Song& s) {
    now += 1 / 60.0;
    win.draw(surf->getCanvas(), 64, 64, 1, now);  // a scene is made from a frame: the clock is fresh
    Value sc;
    {
      const song::SungLive live;
      sc = s.sceneLive(48000, folder);
    }
    keeper->liveDone();
    return std::string(instOf(sc).get("vn").str());
  }
  Keeper::State state() { return keeper->state(); }
  std::vector<Line> lines() { return singer::linesOf(inst, tempo); }
};

// ---- songs
struct Phrase { double at; int notes; double len = 1; };  // clip beats
void make(song::Song& s, const std::vector<Phrase>& P, const std::string& words, double bpm = 120, double clipAt = 0) {
  s.restore(parse(R"({"bpm":)" + num(bpm) + R"(,"tracks":[{"id":"v","name":"Voice","type":"synth","inst":{"preset":"thrt","type":"thrt","size":16},"clips":[]}]})"), "start");
  std::vector<song::Song::ENote> N;
  double end = 0;
  for (const Phrase& p : P)
    for (int i = 0; i < p.notes; ++i) {
      song::Song::ENote e;
      e.s = p.at + i * p.len, e.l = p.len, e.p = 60 + i % 5;
      N.push_back(e);
      end = std::max(end, e.s + e.l);
    }
  const std::string id = s.addMidiClip(0, clipAt, std::ceil(end / 4) * 4);
  s.setClipNotes(id, N, false);
  vocals::setText(s, id, words);
}
std::string clipOf(const song::Song& s) { return std::string(s.value().get("tracks").at(0).get("clips").at(0).get("id").str()); }
const std::string kNone(16, '0');  // "vn" of a real singer with nothing finished
const std::vector<Phrase> kThree = {{0, 3}, {8, 3}, {16, 3}};
const char* const kWords = "hold me now\nkeep us warm\ncome and stay";

std::string soundsOf(const std::string& word) {  // as a note's "word" has them: "HH-OW1-L-D"
  al::vox::Said said;
  std::string o = al::vox::joinSounds(al::vox::soundsOf(word, &said));
  std::replace(o.begin(), o.end(), ' ', '-');
  return o;
}
// the words and pitches of a line's notes, rests left out
std::vector<std::string> wordsIn(const Line& l) {
  std::vector<std::string> v;
  for (const singer::Syl& n : l.notes)
    if (!n.word.empty()) v.push_back(n.word);
  return v;
}
bool has(const Line& l, const std::string& word) {
  const auto v = wordsIn(l);
  return std::find(v.begin(), v.end(), soundsOf(word)) != v.end();
}
std::string keys(const std::vector<Line>& L) {
  std::string o;
  for (const Line& l : L) o += l.key("n") + " ";
  return o;
}

// ============================================================================================ 1: the lines
void lines(const std::string& out) {
  Rig r(out + "/lines");
  r.log->here = false;
  {
    song::Song s;
    make(s, kThree, kWords, 120, 8);
    r.scene(s);
    const auto L = r.lines();
    check(L.size() == 3, "one line per text line: " + num((double)L.size()));
    if (L.size() != 3) return;
    const char* said[3][3] = {{"hold", "me", "now"}, {"keep", "us", "warm"}, {"come", "and", "stay"}};
    bool rests = true, words = true, pitches = true, types = true;
    for (int i = 0; i < 3; ++i) {
      const Line& l = L[(size_t)i];
      const auto &a = l.notes.front(), &b = l.notes.back();
      rests &= nearly(a.sec, .3) && nearly(b.sec, .5) && a.word.empty() && b.word.empty() && a.type == 1 && b.type == 1 && !a.pitch && !b.pitch;
      words &= l.notes.size() == 5 && wordsIn(l) == std::vector<std::string>{soundsOf(said[i][0]), soundsOf(said[i][1]), soundsOf(said[i][2])};
      for (size_t k = 1; k + 1 < l.notes.size(); ++k) {
        pitches &= l.notes[k].pitch == 60 + (int)k - 1 && nearly(l.notes[k].sec, .5);
        types &= l.notes[k].type == 2;
      }
    }
    check(rests, "a rest of .3 s in front, and .5 s behind for the voice to die away");
    check(words, "the right words");
    check(pitches, "the notes' pitches and lengths");
    check(types, "each word begins with type 2");
    // at 120 bpm a second is two beats; the clip starts at beat 8
    check(nearly(L[0].beat, 8) && nearly(L[0].at, 8 - .6) && nearly(L[0].from, 8, 1e-5) && nearly(L[0].to, 11, 1e-5),
          "constant tempo: at " + num(L[0].at) + " from " + num(L[0].from) + " to " + num(L[0].to));
    check(nearly(L[1].beat, 16) && nearly(L[1].at, 15.4) && nearly(L[2].beat, 24) && nearly(L[2].at, 23.4) && L[0].to <= L[1].from + 1e-9 && L[1].to <= L[2].from + 1e-9,
          "the other lines stand at their beats, none over the next");
    const std::string first = keys(L);
    r.scene(s);
    check(keys(r.lines()) == first && L[0].key("n") != L[1].key("n") && L[0].key("n") != L[0].key("m"), "the same words and notes twice: the same key; another network: another");
    song::Song again;
    make(again, kThree, kWords, 120, 40);
    r.scene(again);
    check(keys(r.lines()) == first, "the same line elsewhere in the song has the same key");
    check(vocals::setTake(s, clipOf(s), 0, 1), "another take is taken");
    r.scene(s);
    auto M = r.lines();
    check(M.size() == 3 && M[0].seed != L[0].seed && M[0].key("n") != L[0].key("n") && M[1].key("n") == L[1].key("n"), "another take: another key, that line only");
    s.undo();
    check(vocals::setPerson(s, 0, "juno"), "another singer is taken");
    r.scene(s);
    M = r.lines();
    check(M.size() == 3 && M[0].who == "juno" && M[0].who != L[0].who && M[0].key("n") != L[0].key("n"), "another singer: another key");
    s.undo();
    const Value N = s.clipValue(clipOf(s)).get("notes");
    check(N.size() == 9, "nine notes");
    s.editClip(clipOf(s), "Length", [&](Value& c) {
      std::vector<Value> v;
      for (size_t i = 0; i < N.size(); ++i) v.push_back(i == 2 ? fm::objWith(N.at(i), fm::key("l"), Value::num(.75)) : N.at(i));
      c = fm::objWith(c, fm::key("notes"), fm::makeArr(std::move(v)));
      return true;
    });
    r.scene(s);
    M = r.lines();
    check(M.size() == 3 && M[0].key("n") != L[0].key("n") && M[1].key("n") == L[1].key("n"), "another note length: another key");
    s.undo();

    vocals::setCrew(s, 0, {{0, "lead", "", 0, 0, false, 100}, {1, "dbl", "", .5, .5, false, 100}, {2, "oct", "", -.5, .5, false, 100}});
    r.scene(s);
    {
      const auto D = r.lines();
      std::vector<Line> P[3];
      for (const Line& l : D) if (l.part >= 0 && l.part < 3) P[l.part].push_back(l);
      check(D.size() == 9 && P[0].size() == 3 && P[1].size() == 3 && P[2].size() == 3, "every singer has the three lines: " + num((double)D.size()));
      if (P[0].size() == 3 && P[1].size() == 3 && P[2].size() == 3) {
        check(keys(P[0]) == first && P[0][0].lead && !P[1][0].lead && !P[2][0].lead, "the lead's stay as they were");
        double most = 0;
        for (int i = 0; i < 3; ++i) most = std::max(most, std::fabs(P[1][(size_t)i].from - P[0][(size_t)i].from) / 2);
        check(P[1][0].key("n") != P[0][0].key("n") && P[1][0].seed != P[0][0].seed && wordsIn(P[1][0]) == wordsIn(P[0][0]) && P[1][0].notes[1].pitch == P[0][0].notes[1].pitch,
              "a double: the same words and notes in a take of its own");
        check(most > .001 && most < .08, "and not to the millisecond with the lead: " + num(most) + " s");
        check((P[2][0].notes[1].pitch - P[0][0].notes[1].pitch) % 12 == 0 && P[2][0].notes[1].pitch != P[0][0].notes[1].pitch, "an octave away");
      }
    }
    vocals::setCrew(s, 0, {{0, "lead", "", 0, 0, true, 100}, {1, "dbl", "", .5, .5, false, 100}});
    r.scene(s);
    {
      bool lead = false;
      for (const Line& l : r.lines()) lead |= l.lead;
      check(r.inst.get("vs").size() == 9 && r.lines().size() == 3 && !lead, "lead off: the double alone");
    }
  }
  {  // one line right after the other
    song::Song s;
    make(s, {{0, 6}}, "hold me now\nkeep us warm", 120, 8);
    r.scene(s);
    const auto L = r.lines();
    check(L.size() == 2 && L[0].notes.size() == 5 && nearly(L[0].notes[3].sec, .275, .02) && nearly(L[1].from, 11, 1e-5),
          "the last note of a line leaves room for a breath, the next line begins on its beat: " + num(L.size() == 2 ? L[0].notes[3].sec : 0));
    make(s, {{0, 3}}, "hold me now", 120, 0);
    r.scene(s);
    const auto M = r.lines();
    check(M.size() == 1 && nearly(M[0].at, 0) && M[0].notes.front().type == 2, "a line on the song's first beat has no rest before it");
  }
  {  // held notes
    song::Song s;
    make(s, {{0, 3}}, "hold", 120, 8);
    r.scene(s);
    const auto L = r.lines();
    check(L.size() == 1 && L[0].notes.size() == 5 && L[0].notes[1].type == 2 && L[0].notes[2].type == 3 && L[0].notes[3].type == 3 &&
              wordsIn(L[0]) == std::vector<std::string>(3, soundsOf("hold")),
          "a held vowel: type 3 with the same word");
  }
  {  // a long line: 24 s without a rest
    song::Song s;
    std::string words;
    for (int i = 0; i < 12; ++i) words += "singing ";
    make(s, {{0, 24, 2}}, words, 120, 8);
    r.scene(s);
    const auto L = r.lines();
    check(L.size() >= 2, "a line over 18 s is split: " + num((double)L.size()));
    bool shortEnough = true, atWord = true;
    size_t n = 0;
    for (const Line& l : L) {
      shortEnough &= l.seconds() <= 18 + .8 + 1e-6;
      atWord &= l.notes.size() > 2 && l.notes[1].type == 2 && !(wordsIn(l).size() % 2);
      n += wordsIn(l).size();
    }
    check(shortEnough && n == 24, "no part is longer than 18 s and no note is lost: " + num((double)n));
    check(atWord, "cut between words");
  }
}

// ============================================================================================ 1 and 2: tempo changes
void tempoChange(const std::string& out) {
  Rig r(out + "/tempo");
  song::Song s;
  make(s, kThree, kWords, 120, 8);
  vocals::setCrew(s, 0, {{0, "lead", "", 0, 0, false, 100}, {1, "up", "", .5, .5, false, 100}});
  s.setChords({{8, 4, 0, "maj"}, {12, 4, 7, "maj"}, {16, 8, 5, "maj"}});
  s.setTempoMap({{0, 120, false}, {12, 90, false}}, false);
  r.scene(s);
  r.singAll();
  auto at = [](double b) { return b <= 12 ? b : 12 + (b - 12) * 120 / 90; };  // the engine's line: beats of 120
  auto L = r.lines();
  L.erase(std::remove_if(L.begin(), L.end(), [](const Line& l) { return !l.lead; }), L.end());
  check(L.size() == 3, "three lines with a tempo change");
  if (L.size() != 3) return;
  check(nearly(L[0].at, at(8) - .6, 1e-5) && nearly(L[1].beat, 16) && nearly(L[1].at, at(16) - .6, 1e-5) && nearly(L[2].at, at(24) - .6, 1e-5),
        "tempo change: at " + num(L[1].at) + " for " + num(at(16) - .6));
  check(nearly(L[1].from, at(16), 1e-5) && nearly(L[1].to, at(19), 1e-5) && nearly(L[1].notes[1].sec, 60. / 90, 1e-5),
        "tempo change: from " + num(L[1].from) + " to " + num(L[1].to) + ", notes in seconds of the new tempo");
  const std::string vn = r.scene(s);
  Value sc;
  {
    const song::SungLive live;
    sc = s.sceneLive(48000, r.folder);
  }
  const Value node = nodeOf(sc), line = song::lineNodeValue(node, r.tempo), a = node.get("inst"), b = line.get("inst");
  check(vn.size() == 16 && b.get("vn").str() == vn, "the engine's node keeps vn");
  bool vs = a.get("vs").size() == 9 && b.get("vs").size() == 9, vr = a.get("vr").size() && b.get("vr").size() == a.get("vr").size();
  for (size_t i = 0; i < b.get("vs").size(); ++i)
    vs &= nearly(b.get("vs").at(i).at(0).num(), at(a.get("vs").at(i).at(0).num()), 1e-5);
  for (size_t i = 0; i < b.get("vr").size(); ++i) vr &= nearly(b.get("vr").at(i).num(), at(a.get("vr").at(i).num()), 1e-5);
  check(vs, "vs is on the engine's line");
  check(vr, "vr is on the engine's line");
  const Value tl = a.get("vk").get("tl"), tl2 = b.get("vk").get("tl");
  bool vk = tl.size() > 1 && tl2.size() == tl.size();
  for (size_t i = 0; vk && i < tl.size(); ++i) vk &= i % 2 ? tl2.at(i).num() == tl.at(i).num() : nearly(tl2.at(i).num(), at(tl.at(i).num()), 1e-5);
  check(vk, "vk is on the engine's line");
  check(b.get("vs").size() > 3 && nearly(L[1].at + .6, b.get("vs").at(3).at(0).num(), 1e-5), "a line and the score begin its first note at the same beat");
}

// ============================================================================================ 2: the scene and the shelf
double gainAt(const std::vector<std::pair<float, float>>& g, double t) {
  if (g.empty()) return 1;
  if (t <= g.front().first) return g.front().second;
  for (size_t i = 1; i < g.size(); ++i)
    if (t < g[i].first) return g[i - 1].second + (g[i].second - g[i - 1].second) * (t - g[i - 1].first) / std::max(1e-6f, g[i].first - g[i - 1].first);
  return g.back().second;
}
void shelfSet(const std::string& out) {
  Rig r(out + "/shelf");
  song::Song s;
  make(s, kThree, kWords, 120, 8);
  check(r.scene(s) == kNone && r.state().lines == 3 && !r.state().ready, "at first vn is all zeros: silence");
  check(r.sing(), "the first line is sung");
  check(r.changed == 1, "the app is told once: " + num(r.changed));
  const std::string one = r.scene(s);
  check(one.size() == 16 && one.find_first_not_of("0123456789abcdef") == std::string::npos, "then vn, 16 hex: " + one);
  const auto L = r.lines();
  if (const shelf::Set* set = shelf::Shelf::get().take(shelf::idOf(one))) {
    check(set->lines.size() == 1 && nearly(set->bps, 2), "its set has the one line, at the song's tempo");
    if (set->lines.size() == 1 && L.size() == 3) {
      const shelf::Line& l = set->lines[0];
      check(nearly(l.at, L[0].at) && nearly(l.from, L[0].from) && nearly(l.to, L[0].to) && l.wav && l.wav->size() == (size_t)std::llround(L[0].seconds() * 24000),
            "with the right place and sound");
      double t = 0, sum = 0;
      size_t n = 0;
      for (const singer::Syl& y : L[0].notes) {
        if (!y.word.empty())
          for (size_t i = (size_t)((t + .05) * 24000); i < (size_t)((t + y.sec - .05) * 24000) && i < l.wav->size(); ++i, ++n) {
            const double v = (*l.wav)[i] * gainAt(l.gain, i / 24000.0);
            sum += v * v;
          }
        t += y.sec;
      }
      const double rms = n ? std::sqrt(sum / (double)n) : 0;
      check(nearly(rms, .5, .03), "sung parts times gain are about .5: " + num(rms));
    }
    shelf::Shelf::give(set);
  } else
    check(false, "the set is on the shelf");
  check(r.scene(s) == one, "nothing changed: the same vn");
  check(r.sing(), "the second line");
  const std::string two = r.scene(s);
  check(two.size() == 16 && two != one, "a line more: another vn");
  r.singAll();
  const std::string all = r.scene(s);
  const shelf::Set* set = shelf::Shelf::get().take(shelf::idOf(all));
  check(set && set->lines.size() == 3 && set->lines[0].at < set->lines[1].at && set->lines[1].at < set->lines[2].at, "all three, in song order");
  shelf::Shelf::give(set);
  check(r.state().ready == 3 && !r.state().failed && !r.state().singing && r.keeper->lineIs("v", 8) == Keeper::Is::Ready, "state: all ready");
  check(!r.log->overlaps && r.log->asked.size() == 3, "one line at a time, each once");
}

// ============================================================================================ 3: the queue
void queue(const std::string& out) {
  {
    Rig r(out + "/queue-settle");
    song::Song s;
    make(s, kThree, kWords);
    r.beat = 9;
    r.scene(s);
    r.run(Keeper::kSettle - .1);
    check(r.log->asked.empty(), "nothing before the settle time");
    r.run(.2);
    check(r.log->asked.size() == 1, "then it begins");
    r.singAll();
    const auto& a = r.log->asked;
    check(a.size() == 3 && nearly(a[0].beat, 8) && nearly(a[1].beat, 16) && nearly(a[2].beat, 0), "from the playhead on, then what is before it");
  }
  {
    Rig r(out + "/queue-in");
    song::Song s;
    make(s, kThree, kWords);
    r.beat = 9.5;  // inside the second line
    r.scene(s);
    r.busy();
    check(!r.log->asked.empty() && nearly(r.log->asked[0].beat, 8), "the line the playhead stands in comes first");
  }
  {  // the same in a fast and in a slow song
    Rig r(out + "/queue-fast");
    song::Song s;
    make(s, {{0, 4}, {8, 4}}, "hold me now please\nkeep us warm tonight", 200);
    r.beat = 3.8;
    r.scene(s);
    r.busy();
    check(!r.log->asked.empty() && nearly(r.log->asked[0].beat, 0), "200 bpm: the line the playhead stands in (at its end) comes first: beat " +
                                                                      num(r.log->asked.empty() ? -1 : r.log->asked[0].beat));
  }
  {
    Rig r(out + "/queue-slow");
    song::Song s;
    make(s, {{0, 4}, {8, 4}}, "hold me now please\nkeep us warm tonight", 60);
    r.beat = 7;
    r.scene(s);
    r.busy();
    check(!r.log->asked.empty() && nearly(r.log->asked[0].beat, 8), "60 bpm: a line that ended 3 beats ago does not come before the next one: beat " +
                                                                      num(r.log->asked.empty() ? -1 : r.log->asked[0].beat));
  }
  {
    Rig r(out + "/queue-edit");
    song::Song s;
    make(s, kThree, kWords);
    r.scene(s);
    r.busy();
    check(r.log->asked.size() == 1 && nearly(r.log->asked[0].beat, 0), "the first line is sung");
    check(r.state().singing && r.keeper->lineIs("v", 0) == Keeper::Is::Singing && r.keeper->lineIs("v", 8) == Keeper::Is::Waiting, "state: singing, waiting");
    vocals::setWord(s, clipOf(s), 7, "then");  // in the third line
    r.scene(s);
    check(!r.log->stops, "an edit elsewhere does not stop it");
    r.sing();
    r.busy();
    check(r.log->asked.size() == 2 && nearly(r.log->asked[1].beat, 16) && has(r.log->asked[1], "then"), "the line edited last comes first");
    vocals::setWord(s, clipOf(s), 7, "so");  // the one that is sung now
    r.scene(s);
    check(r.log->stops == 1, "a line edited while it is sung is stopped: " + num(r.log->stops));
    r.until([&] { return r.log->asked.size() == 3; });
    check(r.log->asked.size() == 3 && has(r.log->asked[2], "so"), "and the new one is sung");
    check(!r.state().failed && !r.log->overlaps, "a stopped line has not failed");
  }
  {
    Rig r(out + "/queue-alike");
    song::Song s;
    make(s, {{0, 3}, {8, 3}}, "la la la\nla la la", 120, 8);
    r.scene(s);
    r.singAll();
    check(r.log->asked.size() == 1 && r.state().lines == 2 && r.state().ready == 2, "two lines alike are sung once: " + num((double)r.log->asked.size()));
  }
}

// ============================================================================================ 4: waiting
void waiting(const std::string& out) {
  song::Song s;
  make(s, kThree, kWords);
  {
    Rig r(out + "/wait");
    r.waits = true;
    r.scene(s);
    r.run(3);
    check(r.log->asked.empty() && r.state().waits == "power" && !r.wakes(), "waits(): nothing starts, no wake-ups");
    r.waits = false;
    r.keeper->look();
    r.run(1);
    check(r.log->asked.size() == 1 && r.state().waits.empty(), "look() goes on after");
  }
  {
    Rig r(out + "/wait-play");
    r.playing = true;
    r.scene(s);
    r.run(3);
    check(r.log->asked.empty() && r.state().waits == "Stop" && !r.wakes(), "playing, not fast: nothing starts");
    r.playing = false;
    r.keeper->look();
    r.run(1);
    check(r.log->asked.size() == 1, "after Stop it goes on");
  }
  {
    Rig r(out + "/wait-fast", [](Log& l) { l.fast = true; });
    r.playing = true;
    r.scene(s);
    r.run(1);
    check(r.log->asked.size() == 1 && r.state().waits.empty(), "a fast one sings while playing");
  }
}

// ============================================================================================ 5 and 7: the folder, an export
int filesIn(const std::string& dir, const std::string& ext) {
  int n = 0;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(fs::u8path(dir), ec)) n += e.path().extension() == ext;
  return n;
}
std::string exported(const song::Song& s, const Rig& r) { return std::string(instOf(parse(s.sceneJson(48000, r.folder))).get("vn").str()); }
void cache(const std::string& out) {
  const std::string dir = out + "/cache";
  song::Song s;
  make(s, kThree, kWords);
  std::string vn;
  {
    Rig r(dir);
    check(exported(s, r) == kNone && !r.state().lines, "an export before anything is sung: silence, nothing queued");
    r.run(2);
    check(r.log->asked.empty() && !r.wakes(), "and nothing is asked for");
    r.scene(s);
    r.sing();
    r.busy();
    const Keeper::State a = r.state();
    check(exported(s, r) != kNone, "an export uses a finished line");
    const std::string id = clipOf(s);
    vocals::setWord(s, id, 4, "them");
    exported(s, r);
    r.run(.5);
    const Keeper::State b = r.state();
    check(b.lines == a.lines && b.ready == a.ready && b.singing && !r.log->stops && r.log->asked.size() == 2, "an export changes nothing in the queue");
    s.undo();
    r.singAll();
    vn = r.scene(s);
    check(filesIn(dir, ".wav") == 3 && !filesIn(dir, ".part"), "three files, no .part");
    check(exported(s, r) == vn, "an export has the same lines");
  }
  std::ofstream(fs::u8path(dir + "/left.wav.part")) << "half a line";
  {
    Rig r(dir, [](Log& l) { l.here = false; });
    check(!fs::exists(fs::u8path(dir + "/left.wav.part")), "a leftover .part file is removed");
    const std::string got = r.scene(s);
    check(got == vn && r.state().ready == 3, "a second keeper has everything at once, also without the network's file: " + got);
    r.run(2);
    check(r.log->asked.empty() && !r.wakes(), "and asks the network nothing");
  }
  std::string bad;
  for (auto& e : fs::directory_iterator(fs::u8path(dir))) bad = e.path().string();
  std::ofstream(fs::u8path(bad), std::ios::binary | std::ios::trunc) << "not a sound";
  {
    Rig r(dir);
    r.scene(s);
    check(r.state().ready == 2, "a damaged file is not used: " + num(r.state().ready));
    r.singAll();
    check(r.log->asked.size() == 1 && r.state().ready == 3 && r.scene(s) == vn, "it is sung again, that one only: " + num((double)r.log->asked.size()));
  }
  {  // the robot effect is chosen
    Rig r(dir);
    vocals::setAlgorithm(s, 0, "sketch");
    check(r.scene(s).empty() && !r.state().lines && exported(s, r).empty(), "the robot effect: no lines, no vn");
    r.run(2);
    check(r.log->asked.empty(), "and nothing is sung");
  }
}

// ============================================================================================ 5b: an edited line goes on in its last version
void renewing(const std::string& out) {
  Rig r(out + "/renew");
  song::Song s;
  make(s, kThree, kWords);
  r.scene(s);
  r.singAll();
  const std::string before = r.scene(s);
  vocals::setWord(s, clipOf(s), 4, "them");
  const std::string vn = r.scene(s);
  Keeper::State a = r.state();
  check(a.lines == 3 && a.ready == 2 && a.renewing == 1 && !a.missing, "a word changed: two ready, one renewing");
  check(r.keeper->renews("v", 8) && !r.keeper->renews("v", 0) && r.keeper->lineIs("v", 8) != Keeper::Is::Ready, "and that line knows it");
  const shelf::Set* x = shelf::Shelf::get().take(shelf::idOf(before));
  const shelf::Set* y = shelf::Shelf::get().take(shelf::idOf(vn));
  check(x && y && y->lines.size() == 3 && y->lines[1].wav == x->lines[1].wav, "its last version is still heard");
  shelf::Shelf::give(x);
  shelf::Shelf::give(y);
  check(r.scene(s) == vn, "nothing new: the same vn");
  r.singAll();
  const std::string after = r.scene(s);
  a = r.state();
  check(after != vn && a.ready == 3 && !a.renewing && !r.keeper->renews("v", 8), "then the new one");
  // the words go: nothing old is left behind
  vocals::setText(s, clipOf(s), "hold me now");
  r.scene(s);
  r.log->here = false;
  vocals::setWord(s, clipOf(s), 0, "keep");
  r.scene(s);
  a = r.state();
  check(a.missing && !a.singing, "without the download state() says so");
}

// ============================================================================================ 6: failing
void failing(const std::string& out) {
  song::Song s;
  make(s, kThree, kWords);
  for (const Way way : {Way::Fails, Way::Silent}) {
    const std::string what = way == Way::Fails ? "fails" : "is silent";
    Rig r(out + (way == Way::Fails ? "/fail" : "/silent"));
    r.scene(s);
    r.sing(way);
    r.busy();
    check(r.log->asked.size() == 2 && nearly(r.log->asked[1].beat, 0) && !r.state().failed, "a line that " + what + " once is asked again");
    r.sing(way);
    check(r.state().failed == 1 && r.keeper->lineIs("v", 0) == Keeper::Is::Failed, "a line that " + what + " twice is Failed");
    r.singAll();
    r.scene(s);
    r.run(2);
    check(r.log->asked.size() == 4 && r.state().ready == 2 && r.state().failed == 1, "not asked again, the others go on: " + num((double)r.log->asked.size()));
    check(!filesIn(r.folder, ".part") && filesIn(r.folder, ".wav") == 2, "nothing of the failed one is kept");
  }
  {
    Rig r(out + "/broken");
    r.scene(s);
    r.busy();
    r.log->broken = "too old";
    r.sing(Way::Fails);
    r.run(3);
    check(r.state().broken == "too old" && r.log->asked.size() == 1, "broken() shows in state(), nothing more is asked");
  }
  {
    Rig r(out + "/broken-first", [](Log& l) { l.broken = "too old"; });
    check(r.scene(s) == kNone && r.state().broken == "too old", "broken from the start: silence, and state() says why");
    r.run(2);
    check(r.log->asked.empty() && !r.wakes(), "nothing is asked, no wake-ups");
  }
}

// ============================================================================================ 8: rest, let go, quit
void resting(const std::string& out) {
  song::Song s;
  make(s, kThree, kWords);
  {
    Rig r(out + "/rest");
    r.run(2);
    check(!r.wakes(), "a new keeper has no wake-ups");
    r.scene(s);
    for (int i = 0; i < 3; ++i) r.sing();  // no waiting for a fourth: the minute starts here
    r.run(Keeper::kRest - 3, .25);
    check(!r.log->rests, "no rest() before " + num(Keeper::kRest) + " s");
    r.run(5, .25);
    check(r.log->rests == 1, "rest() after " + num(Keeper::kRest) + " s without work: " + num(r.log->rests));
    check(!r.wakes(), "then no wake-ups are left");
    r.run(200, 1);
    check(r.log->rests == 1, "and no second rest()");
  }
  {
    Rig r(out + "/let-go");
    r.scene(s);
    r.busy();
    r.log->here = false;  // the file is removed right after
    r.keeper->letGo();
    r.run(3);
    check(r.log->rests >= 1 && !r.log->busy() && r.log->asked.size() == 1 && !r.state().failed && !filesIn(r.folder, ".part"),
          "letGo() in the middle of a line: dropped, not failed");
    check(!r.wakes(), "no wake-ups without the network");
    r.log->here = true;
    r.keeper->look();
    r.singAll();
    check(r.state().ready == 3, "the file is back: all are sung");
  }
  {
    Rig r(out + "/quit");
    r.scene(s);
    r.busy();
    const int changed = r.changed, shows = r.shows;
    r.keeper->quit();
    check(!r.log->busy() && r.log->rests == 1 && r.changed == changed && r.shows == shows, "quit() in the middle of a line: nobody is called");
  }
  {
    auto r = std::make_unique<Rig>(out + "/gone");
    r->scene(s);
    r->busy();
    auto log = r->log;
    auto late = log->done;
    r.reset();
    if (late) late(true, "");
    check((bool)late, "an answer after the keeper is gone does nothing");
  }
}

// ============================================================================================ 9: SoulX's own rows
// the whole numbers of a GGUF file by name, read without ggml (tools/soulx-lab/case-f3.gguf has no key but its kind)
std::map<std::string, std::vector<int32_t>> ggufInts(const std::string& path) {
  std::map<std::string, std::vector<int32_t>> out;
  std::ifstream f(fs::u8path(path), std::ios::binary);
  const std::string d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  size_t p = 0;
  bool bad = false;
  auto read = [&](size_t n) {
    uint64_t v = 0;
    if (p + n > d.size()) bad = true;
    else std::memcpy(&v, d.data() + p, n);
    p += n;
    return v;
  };
  auto str = [&] {
    const uint64_t n = read(8);
    if (bad || n > d.size() - p) { bad = true; return std::string(); }
    p += n;
    return d.substr(p - n, n);
  };
  if (d.compare(0, 4, "GGUF")) return out;
  p = 4;
  read(4);
  const uint64_t tensors = read(8), keys = read(8);
  for (uint64_t i = 0; i < keys && !bad; ++i) {
    str();
    if (read(4) != 8) return out;  // only text is there
    str();
  }
  struct T { std::string name; uint64_t n, at; uint64_t type; };
  std::vector<T> all;
  for (uint64_t i = 0; i < tensors && !bad; ++i) {
    T t{str(), 1, 0, 0};
    for (uint64_t k = read(4); k-- && !bad;) t.n *= read(8);
    t.type = read(4);
    t.at = read(8);
    all.push_back(t);
  }
  const size_t base = (p + 31) / 32 * 32;
  for (const T& t : all)
    if (!bad && t.type == 26 && base + t.at + t.n * 4 <= d.size()) {
      out[t.name].resize(t.n);
      std::memcpy(out[t.name].data(), d.data() + base + t.at, t.n * 4);
    }
  return out;
}
void rows() {
  const std::string path = std::string(FN_REPO_DIR) + "/tools/soulx-lab/case-f3.gguf";
  if (!fs::exists(fs::u8path(path))) { std::printf("no case-f3.gguf: the rows are not checked\n"); return; }
  auto T = ggufInts(path);
  std::map<int, std::string> name;
  for (const char* b : {"AA", "AE", "AH", "AO", "AW", "AY", "B", "CH", "D", "DH", "EH", "ER", "EY", "F", "G", "HH", "IH", "IY", "JH", "K", "L", "M", "N", "NG", "OW", "OY", "P", "R", "S", "SH", "T", "TH", "UH", "UW", "V", "W", "Y", "Z", "ZH"})
    for (const char* stress : {"0", "1", "2", ""})
      if (const int id = singer::soundId(std::string(b) + stress); id >= 10) name.emplace(id, std::string(b) + stress);
  // the notes are read back from the rows and where each begins; scoreOf has to make the same rows and frames of them
  for (const std::string k : {"v.", "s."}) {
    const auto &ph = T[k + "phoneme"], &pitch = T[k + "pitch"], &type = T[k + "type"], &frame = T[k + "frame"];
    check(ph.size() > 3 && pitch.size() == ph.size() && type.size() == ph.size() && !frame.empty(), k + "rows are read");
    if (ph.size() <= 3 || pitch.size() != ph.size() || type.size() != ph.size() || frame.empty()) continue;
    std::vector<singer::Syl> N;
    std::vector<size_t> starts;
    bool whole = true;
    for (size_t i = 1; i < ph.size(); ++i) {
      if (ph[i] != 4) { whole = false; break; }
      const size_t at = (size_t)(std::find(frame.begin(), frame.end(), (int)i) - frame.begin());
      singer::Syl n;
      n.pitch = pitch[i], n.type = type[i];
      for (++i; i < ph.size() && ph[i] != 5; ++i)
        if (ph[i] != 1 && ph[i] != 9) n.word += (n.word.empty() ? "" : "-") + name[ph[i]];
      starts.push_back(at);
      N.push_back(n);
      whole &= at < frame.size();
    }
    check(whole && !N.empty(), k + "every note has its place in the frames");
    if (!whole || N.empty()) continue;
    for (size_t i = 0; i < N.size(); ++i) N[i].sec = (double)((i + 1 < N.size() ? starts[i + 1] : frame.size()) - starts[i]) * .02;
    N.back().sec += 1e-7;
    const soulx::Score r = singer::scoreOf(N);
    check(r.phoneme == ph, k + "phoneme rows as SoulX's");
    check(r.pitch == pitch, k + "pitch rows as SoulX's");
    check(r.type == type, k + "type rows as SoulX's");
    size_t differ = r.frame.size() == frame.size() ? 0 : frame.size();
    for (size_t i = 0; !differ && i < frame.size(); ++i) differ += r.frame[i] != frame[i];
    check(r.frame == frame, k + "frames as SoulX's (" + num((double)r.frame.size()) + " for " + num((double)frame.size()) + ")");
  }
}
// ============================================================================================ the pitch: measured, changed, put together
void pitches() {
  // a voice made of eight overtones: a rest, C4 with a slide into it, up to G4 with a swing, a rest
  const std::vector<singer::Syl> N{{.3, "", 0, 1}, {.8, "AA1", 60, 2}, {1, "AA1", 67, 2}, {.4, "", 0, 1}};
  std::vector<float> x((size_t)(2.5 * 24000), 0.f);
  auto cents = [](double t) { return t < 1.1 ? 6000 - 150 * std::exp(-(t - .3) / .05) : 6700 + 50 * std::sin((t - 1.1) * 2 * 3.14159265358979 * 5.5); };
  double ph = 0;
  for (size_t i = 7200; i < (size_t)(2.1 * 24000); ++i) {
    ph += 440 * std::exp2((cents(i / 24000.) - 6900) / 1200) / 24000;
    for (int k = 1; k < 9; ++k) x[i] += (float)(.1 / k * std::sin(2 * 3.14159265358979 * k * ph));
  }
  const singer::Curve c = singer::pitchOf(x, N);
  check(c.size() == 125, "a number for each 20 ms: " + num((double)c.size()));
  double most = 0;
  int none = 0, ghost = 0;
  for (size_t f = 0; f < c.size(); ++f) {
    const double t = (f + .5) * .02;
    if (t < .28 || t > 2.12) ghost += c[f] != 0;
    else if (t > .33 && t < 2.07 && std::fabs(t - 1.1) > .03) c[f] ? most = std::max(most, std::fabs(c[f] - cents(t))) : ++none;
  }
  check(!none && !ghost && most < 12, "the pitch is measured: " + num(most) + " cents off at most, " + num(none) + " missing, " + num(ghost) + " in a rest");

  singer::Shape s;
  s.from = 1.1, s.to = 2.1, s.pitch = 67;
  const singer::Swing own{.4, 5.5};
  check(singer::shaped(c, {s}, own) == c, "no change, the same pitch");
  auto swing = [&](const singer::Curve& q) { int lo = 99999, hi = 0; for (size_t f = 72; f < 98; ++f) lo = std::min(lo, q[f]), hi = std::max(hi, q[f]); return (hi - lo) / 2; };
  s.vibrato = 0;
  const singer::Curve calm = singer::shaped(c, {s}, own);
  s.vibrato = 2;
  const singer::Curve wide = singer::shaped(c, {s}, own);
  check(swing(calm) < 15 && swing(c) > 40 && swing(wide) > 85, "vibrato: none " + num(swing(calm)) + ", as sung " + num(swing(c)) + ", twice " + num(swing(wide)));
  check(std::equal(c.begin(), c.begin() + 55, wide.begin()), "the note before stays as it is");
  s = {};
  s.from = .3, s.to = 1.1, s.pitch = 60, s.slide = 0;
  const singer::Curve straight = singer::shaped(c, {s}, own);
  check(c[16] < 5950 && std::abs(straight[16] - 6000) < 15, "no slide in: " + num(c[16]) + " is " + num(straight[16]));
  s.slide = 1, s.drawn = {{0, 0}, {.5f, 3}, {1, 0}};
  const singer::Curve hill = singer::shaped(c, {s}, own);
  check(std::abs(hill[35] - 6300) < 20 && hill[5] == 0 && hill[60] == c[60], "a drawn hill: " + num(hill[35]));

  std::vector<float> again = x;
  for (float& v : again) v *= -1;  // as unlike as can be
  const std::vector<float> g = singer::graft(x, again, c, calm);
  size_t first = g.size(), last = 0;
  float jump = 0;
  for (size_t i = 1; i < g.size(); ++i) {
    if (g[i] != x[i]) first = std::min(first, i), last = i;
    jump = std::max(jump, std::fabs(g[i] - g[i - 1]));
  }
  check(first > 1.15 * 24000 && last < 2.25 * 24000 && g[40000] == again[40000], "only the changed note is new: " + num(first / 24000.) + " to " + num(last / 24000.));
  check(jump < .3f, "without a click: " + num(jump));
  check(singer::graft(x, again, c, c) == x, "nothing changed, nothing new");
}

// a change is sung on top of the line as it was sung freely
void shaping(const std::string& out) {
  const std::string dir = out + "/shape";
  song::Song s;
  make(s, {{0, 3, 2}, {12, 3, 2}}, "hold me now\nkeep us warm");
  const std::string id = clipOf(s);
  std::string free;
  {
    Rig r(dir);
    r.scene(s);
    check(r.keeper->pitch("v", 0, 99).empty(), "a line that was never sung has no pitch to show");
    r.singAll();
    free = r.scene(s);
    const auto P = r.keeper->pitch("v", 0, 99);
    int on = 0, right = 0;
    for (const auto& p : P)
      if (p.cents) ++on, right += std::abs(p.cents - 100 * (60 + (int)(p.beat >= 12 ? (p.beat - 12) / 2 : p.beat / 2))) <= 31;
    check(on > 200 && right > on * 9 / 10, "the pitch that was sung, at its beats: " + num(right) + " of " + num(on));
    vocals::NoteWord w = vocals::wordAt(s.clipValue(id), 1);
    w.vibrato = 0, w.vibratoSet = true;
    vocals::shapeNote(s, id, 1, w);
    r.scene(s);
    const Keeper::State a = r.state();
    check(a.ready == 1 && a.renewing == 1 && r.keeper->renews("v", 0), "a dot moved: that line is renewed, and heard as it was meanwhile");
    int swings = 0;
    for (const auto& p : r.keeper->pitch("v", 2.6, 3.9)) swings = std::max(swings, std::abs(p.cents - 6100));
    check(swings < 12, "the line on screen follows the hand at once: " + num(swings));
    const size_t n = r.log->asked.size();
    r.busy();
    const Line l = r.log->asked.back();
    check(r.log->asked.size() == n + 1 && !l.along.empty() && fs::is_regular_file(fs::u8path(l.first)), "it is asked for once, along a pitch and with the free line beside it");
    singer::Curve was;
    singer::readSung(l.first, nullptr, was);
    bool same = was.size() == l.along.size(), other = false;
    for (size_t f = 0; same && f < was.size(); ++f) {
      const double t = (f + .5) * .02;
      if (t < 1 || t > 2) same &= was[f] == l.along[f];
      else other |= was[f] != l.along[f];
    }
    check(same && other, "only the changed note's pitch is another one");
    r.log->answer();
    r.run(.5);
    check(r.state().ready == 2 && r.scene(s) != free, "it is there, and heard");
    check(!r.log->busy() && r.log->asked.size() == n + 1, "nothing else is sung");
    s.undo();
    check(r.scene(s) == free && r.state().ready == 2, "undo: the free line is back at once");
    vocals::drawPitch(s, id, 0, {{.1, 0}, {.5, .1}, {.9, 0}}, {{.4, 1}, {.6, 2}});
    const Value ps = s.clipValue(id).get("notes").at(0).get("nex").get("ps");
    check(ps.size() == 4 && nearly(ps.at(1).at(0).num(), .4) && nearly(ps.at(2).at(1).num(), 2), "a stroke takes the place of what lies under it: " + num((double)ps.size()));
    check(vocals::changed(s.clipValue(id), 0) && !vocals::changed(s.clipValue(id), 1), "the note knows that it was changed");
    r.scene(s);
    r.singAll();
    check(r.state().ready == 2, "the drawn line is sung");
  }
  {  // on another computer: only what the song says is known
    Rig r(out + "/shape2");
    r.scene(s);
    r.busy();
    check(r.log->asked.size() == 1 && r.log->asked[0].along.empty(), "a changed line that was never sung is first sung freely");
    r.log->answer();
    r.run(.2);
    r.scene(s);
    r.busy();
    check(r.log->asked.size() == 2 && !r.log->asked[1].along.empty() && r.keeper->renews("v", 0), "then with the change; until then it is heard without");
    r.singAll();
    check(r.state().ready == 2 && r.log->asked.size() == 3, "all lines are there: " + num((double)r.log->asked.size()));
  }
  check(vocals::asSung(s, id, -1) && !vocals::changed(s.clipValue(id), -1) && !s.clipValue(id).get("notes").at(0).get("nex").isObj(), "As sung takes every change away");
  Rig r(dir);
  check(r.scene(s) == free, "and the free lines are heard, without singing");
}

// ============================================================================================ by hand: the real singer in a real song
// --real PROGRAM WEIGHTS: fortuan-singer sings the lines of a small song, and 421Thalamus writes it before and after (OUT/real-*.wav)
#ifdef FN_ENGINE
void real(const std::string& out, const std::string& program, const std::string& weights) {
  song::useThalamus();
  auto e = song::makeEngine();
  std::vector<std::pair<double, std::string>> songs;
  for (const char* who : {"mira", "juno", "sol", "teo", "bruno", "ash"}) songs.push_back({92, who});
  songs.push_back({92, "mira+"});  // with a double left and right, a higher and a lower voice
  const char* only = std::getenv("FN_ONLY");  // "sol": that singer alone
  for (auto [bpm, who] : songs) {
    if (only && who != only) continue;
    const bool choir = who.back() == '+';
    if (choir) who.pop_back();
    const std::string name = who + (choir ? "-choir" : ""), O = out + "/" + name;
    Rig r(O + "/sung");
    singer::SoulxAt at;
    at.program = program, at.logs = O, at.threads = 4;
    at.file = [weights] { return weights; };
    r.win.setRoot(std::make_unique<ui::View>());
    Keeper::Host h;
    h.changed = [&r] { ++r.changed; };
    Keeper* k = r.keeper = r.win.root()->add<Keeper>(singer::makeSoulx(std::move(at)), O + "/sung", std::move(h));
    song::Song s;
    s.restore(parse(R"({"bpm":)" + num(bpm) + R"(,"master":0,"tracks":[{"id":"v","name":"Voice","type":"synth","vol":0.8,"inst":{"preset":"thrt","type":"thrt","size":16},"clips":[]}]})"), "start");
    const bool man = who == "teo" || who == "bruno" || who == "ash";
    const int up = man ? 52 : 64;  // one syllable a note
    const std::vector<std::array<double, 3>> M = {{0, 1.5, 3}, {1.5, .5, 1}, {2, 1, 0}, {3, .5, -2}, {3.5, 1, 0}, {4.5, .5, 0}, {5, 1, 3}, {6, .5, 1}, {6.5, 1.5, 0},
                                                  {8, 1, 3}, {9, .5, 5}, {9.5, 1, 5}, {10.5, .5, 3}, {11, .5, 1}, {11.5, .5, 0}, {12, 1, 1}, {13, 2.5, -2}};
    std::vector<song::Song::ENote> N;
    for (const auto& m : M) { song::Song::ENote n; n.s = m[0], n.l = m[1], n.p = up + (int)m[2]; N.push_back(n); }
    const std::string id = s.addMidiClip(0, 4, 16);
    s.setClipNotes(id, N, false);
    vocals::setText(s, id, "stay with me until the morning light\nhold me close and never let go");
    vocals::setPerson(s, 0, who);
    if (choir) {
      s.setChords({{4, 16, 9, "min"}});
      vocals::setCrew(s, 0, {{0, "lead", "", 0, 0, false, 100}, {1, "dbl", "", -.8, .3, false, 100}, {2, "dbl", "", .8, .3, false, 100}, {3, "up", "juno", .4, .5, false, 100}, {4, "dn", "sol", -.4, .5, false, 100}});
    }
    std::string err;
    auto render = [&](const std::string& f) {
      files::Exporter x(s, *e, O);
      files::ExportSettings q;
      q.limiter = false, q.report = false, q.range = "loop";
      s.setLoop(false, 0, 22);
      x.start(q, O + "/" + f, 0, err);
      for (int i = 0; i < 6000 && x.busy(); ++i) { e->poll(); x.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
      check(x.ok(), name + ": " + f + " is written (" + x.summary() + ")");
    };
    r.scene(s);
    std::printf("%s: %d lines\n", name.c_str(), k->state().lines);
    const auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    for (int had = 0; k->state().ready < k->state().lines && secs() < 900 && k->state().broken.empty();) {
      r.frame(.05);
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      if (k->state().ready != had) { had = k->state().ready; std::printf("  %d ready after %.1f s\n", had, secs()); }
    }
    check(k->state().lines > 0 && k->state().ready == k->state().lines, name + ": every line was sung (" + k->state().broken + ")");
    check(r.scene(s).size() == 16, name + ": the scene names the finished lines");
    render("real.wav");
    {  // the last note with twice the vibrato, the first one bent up and down: only they are new
      vocals::NoteWord w = vocals::wordAt(s.clipValue(id), 16);
      w.vibrato = 2, w.vibratoSet = true;
      vocals::shapeNote(s, id, 16, w);
      vocals::Path now;
      for (const auto& q : k->pitch("v", 4, 5.5)) if (q.cents) now.push_back({(q.beat - 4) / 1.5, q.cents / 100. - N[0].p});
      check(!now.empty() && vocals::drawPitch(s, id, 0, now, {{.4, 0}, {.6, 2}, {.8, -.5}}), name + ": the pitch that was sung is known, and drawn over");
      r.scene(s);
      while (k->state().ready < k->state().lines && secs() < 900 && k->state().broken.empty() && !k->state().failed) { r.frame(.05); std::this_thread::sleep_for(std::chrono::milliseconds(50)); }
      check(k->state().ready == k->state().lines, name + ": the changed lines were sung again");
      r.scene(s);
      render("real-changed.wav");
    }
    k->quit();
  }
}
#endif
}  // namespace

int main(int argc, char** argv) {
  fs::path out = "singer-out";
  for (int i = 1; i + 1 < argc; ++i)
    if (std::string(argv[i]) == "--out") out = fs::u8path(argv[i + 1]);
  out = fs::absolute(out);
  std::error_code ec;
  fs::remove_all(out, ec);  // what an earlier run sang is not this run's
  fs::create_directories(out, ec);
  const std::string O = out.string();
  vocals::useWordList();
#ifdef FN_ENGINE
  for (int i = 1; i + 2 < argc; ++i)
    if (std::string(argv[i]) == "--real") {
      real(O, argv[i + 1], argv[i + 2]);
      return gFails ? 1 : 0;
    }
#endif

  lines(O);
  tempoChange(O);
  shelfSet(O);
  queue(O);
  waiting(O);
  cache(O);
  renewing(O);
  failing(O);
  resting(O);
  pitches();
  shaping(O);
  rows();

  std::printf("singer_test: %d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
