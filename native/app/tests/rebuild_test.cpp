// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Rebuild Song from Audio (rebuild/rebuild.h) against a song whose truth is known, and the exactness on the
// real 421Thalamus: the rebuilt song, rendered, must be the file sample for sample. The scores have floors (kFloor below):
// whoever improves the rebuild raises them, nobody lowers them. docs/native-ui/rebuild.md.
//   fortuan_native_rebuild_test --out DIR [--song F.wav]
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <thread>

#include "ai/ai.h"
#include "arrange/arrange.h"
#include "files/audio.h"
#include "core/app_core.h"
#include "platform/fontmgr.h"
#include "rebuild/rebuild_cmd.h"
#include "song/engine.h"
#include "song/song.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"

using namespace fn;
namespace fs = std::filesystem;

namespace {
int gChecks = 0, gFails = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  if (!ok) ++gFails;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
}
void score(const char* what, double v, double floor) {
  char b[160];
  std::snprintf(b, sizeof b, "score %s %.0f %% (floor %.0f %%)", what, v * 100, floor * 100);
  check(v >= floor - 1e-9, b);
}
// The floors: what the rebuild reaches today on the song below. Only ever raised.
constexpr struct { double tempo, downbeat, sections, bass, kicks, kit; } kFloor{1, 1, 1, 1, 1, .85};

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

// ---- the song whose truth is known: 124 BPM, the first downbeat 0.3 s in; bars: 8 intro (no drums), 16 drop, 8 break, 16 drop
double kSr = 48000;  // and once more at 44100, what most files are
constexpr double kBpm = 124, kStart = 0.3;
constexpr int kBars = 48;
const int kCuts[] = {8, 24, 32};
const int kBassNotes[] = {33, 33, 36, 31};  // one per bar, on the off beats
bool drumsIn(int bar) { return (bar >= 8 && bar < 24) || bar >= 32; }

struct Truth { std::vector<rebuild::Part> parts; ai::Audio mix; std::vector<std::pair<double, int>> bass; std::vector<double> kicks; };
Truth make() {
  Truth T;
  const double beat = 60 / kBpm;
  const size_t n = (size_t)((kStart + kBars * 4 * beat + .2) * kSr);
  auto empty = [&] { ai::Audio a; a.sr = kSr; a.ch.assign(2, std::vector<float>(n)); return a; };
  ai::Audio drums = empty(), bass = empty(), other = empty();
  uint32_t seed = 7;
  auto noise = [&] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (double)(seed % 20001) / 10000 - 1; };
  auto put = [&](ai::Audio& a, double at, double secs, double gain, const std::function<double(double)>& f) {
    const size_t i0 = (size_t)(at * kSr), m = (size_t)(secs * kSr);
    for (size_t i = 0; i < m && i0 + i < n; ++i)
      for (int c = 0; c < 2; ++c) a.ch[c][i0 + i] += (float)(gain * f(i / kSr));
  };
  for (int bar = 0; bar < kBars; ++bar) {
    const double t0 = kStart + bar * 4 * beat;
    const int root = kBassNotes[bar % 4];
    for (int b = 0; b < 4; ++b) {
      const double t = t0 + b * beat;
      if (drumsIn(bar)) {
        T.kicks.push_back(t);
        put(drums, t, .25, .6, [](double x) { return std::sin(2 * ai::kPi * (50 * x + 90 * (1 - std::exp(-x * 40)) / 40)) * std::exp(-x * 14); });
        put(drums, t + beat / 2, .04, .12, [&](double x) { return noise() * std::exp(-x * 90); });
      }
      const double hz = 440 * std::pow(2, (root - 69) / 12.0);
      T.bass.push_back({t + beat / 2, root});
      put(bass, t + beat / 2, beat * .42, .25, [hz](double x) { double v = 0; for (int h = 1; h <= 6; ++h) v += std::sin(2 * ai::kPi * hz * h * x) / h; return v * std::min(1.0, x * 200); });
    }
    put(other, t0, 4 * beat, .05, [](double x) { return std::sin(2 * ai::kPi * 220 * x) + std::sin(2 * ai::kPi * 261.6 * x) + std::sin(2 * ai::kPi * 329.6 * x); });
  }
  T.mix = empty();
  // the mix is what a 24-bit file holds; the "split" that the rebuild gets is not perfect (parts bleed into each other)
  for (size_t i = 0; i < n; ++i)
    for (int c = 0; c < 2; ++c) T.mix.ch[c][i] = drums.ch[c][i] + bass.ch[c][i] + other.ch[c][i] + (float)(noise() * .001);
  rebuild::toGrid(T.mix);
  for (size_t i = 0; i < n; ++i)
    for (int c = 0; c < 2; ++c) { const float d = drums.ch[c][i], b = bass.ch[c][i]; drums.ch[c][i] = .97f * d + .02f * b; bass.ch[c][i] = .97f * b + .02f * d; }
  T.parts = {{"drums", "Drums", 0xffff9f1c, drums}, {"bass", "Bass", 0xff4cc9f0, bass}, {"other", "Other", 0xffb388ff, other}};
  return T;
}

// the open song rendered by the engine at the file's rate
ai::Audio render(AppCore& app, const std::function<void(double)>& frame, const rebuild::Plan& P, double sr) {
  song::Song* s = app.arrangement()->song();
  std::string err;
  song::Engine::BounceJob j;
  j.scene = s->sceneJsonOf(s->value(), sr, s->audioDir());
  j.autoList = s->autoListJson({});
  const std::string dir = app.host().settingsDir();
  j.out = dir + "/exact.wav";
  j.from = 0;
  j.to = std::ceil((double)P.frames / sr * P.bpm / 60);
  j.tail = 0;
  j.rate = (int)sr;
  fs::remove(j.out);
  bool done = false, ok = false;
  app.arrangement()->engine().bounce(j, dir, [&](bool o, std::string why) { ok = o; done = true; if (!o) std::printf("     bounce: %s\n", why.c_str()); });
  for (int i = 0; i < 40000 && !done; ++i) { frame(.02); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
  ai::Audio got;
  if (ok) ai::readWav(j.out, got, err);
  return got;
}
void exact(AppCore& app, const std::function<void(double)>& frame, const ai::Audio& mix, const rebuild::Plan& P, const std::string& what) {
  const ai::Audio got = render(app, frame, P, mix.sr);
  size_t bad = 0;
  float worst = 0;
  const size_t len = mix.frames();
  const bool long_enough = got.frames() >= len + P.pad;
  if (long_enough)
    for (size_t c = 0; c < 2; ++c)
      for (size_t i = 0; i < len; ++i) {
        // compared as the 24-bit file the producer exports
        const float a = std::nearbyint(got.ch[std::min(c, got.ch.size() - 1)][i + P.pad] * 8388608.f), b = mix.ch[std::min(c, mix.ch.size() - 1)][i] * 8388608.f;
        if (a != b) { ++bad; worst = std::max(worst, std::fabs(a - b)); }
      }
  std::printf("     rendered %zu frames, %zu samples differ, by at most %.0f of 8388608\n", got.frames(), bad, worst);
  check(long_enough && bad == 0, "421Thalamus renders " + what + " as the file, bit for bit at 24 bit");
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "rebuild-out", song;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") out = argv[++i];
    else if (std::string(argv[i]) == "--song") song = argv[++i];
  }
  fs::create_directories(out);
  out = fs::absolute(out).string();
  fs::remove_all(out + "/app");

  const Truth T = make();
  const rebuild::Plan P = rebuild::plan(T.mix, T.parts);
  const double beat = 60 / kBpm, pad = P.pad / kSr;

  std::vector<rebuild::Part> all = P.parts;
  check(rebuild::differences(T.mix, all, P.pad) == 0, "the parts add up to the song, sample for sample");
  check(P.parts.size() == 4 && P.parts.back().key == "rest", "drums, bass, other and the rest");
  score("tempo", std::fabs(P.bpm - kBpm) < .26 ? 1 : 0, kFloor.tempo);
  const double bar = 4 * 60 / P.bpm, off = std::fmod(pad + kStart + bar / 2, bar) - bar / 2;
  std::printf("     %.1f BPM, first downbeat %+.0f ms from a bar line\n", P.bpm, off * 1000);
  score("downbeat", std::fabs(off) < .025 ? 1 : 0, kFloor.downbeat);
  const int lead = (int)std::llround((pad + kStart) / bar);
  int found = 0;
  for (int cut : kCuts)
    for (auto& s : P.sections)
      if (s.bar == cut + lead) { ++found; break; }
  std::string names;
  for (auto& s : P.sections) names += s.name + ", ";
  check(names == "Intro, Drop 1, Break, Drop 2, ", "sections are named for what they are: " + names);
  for (auto& s : P.sections) std::printf("     section %s: bar %d, %d bars\n", s.name.c_str(), s.bar + 1, s.bars);
  score("sections", found / 3.0 * std::min(1.0, 4.0 / std::max<size_t>(1, P.sections.size())), kFloor.sections);  // and no more than are there
  auto notesOf = [&](const char* name) {
    for (auto& n : P.notes)
      if (n.name == name) return n.notes;
    return std::vector<rest::HeardNote>{};
  };
  const double spb = 60 / P.bpm;
  const auto bn = notesOf("Bass notes");
  int hit = 0;
  for (auto& [t, pitch] : T.bass)
    for (auto& h : bn)
      if (h.p == pitch && std::fabs(h.s * spb - (t + pad)) < .08) { ++hit; break; }
  score("bass notes", bn.empty() ? 0 : std::sqrt((double)hit / T.bass.size() * std::min(1.0, (double)hit / bn.size())), kFloor.bass);
  const auto dn = notesOf("Drum notes");
  int kicks = 0;
  for (double t : T.kicks)
    for (auto& h : dn)
      if (h.p <= 36 && std::fabs(h.s * spb - (t + pad)) < .06) { ++kicks; break; }
  score("kick hits", T.kicks.empty() ? 0 : (double)kicks / T.kicks.size(), kFloor.kicks);
  std::printf("     %zu bass notes heard (%zu true), %zu drum hits\n", bn.size(), T.bass.size(), dn.size());

  // ---- in the app, played by the real engine
  song::useThalamus(argv[0]);
  TestHost host;
  host.dir = out + "/app";
  fs::create_directories(host.dir);
  AppCore app(host, 50, false);
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1280, 820, SkColorSpace::MakeSRGB()));
  double now = 0;
  auto frame = [&](double dt = 1 / 60.0) { now += dt; app.engineReady(); if (app.needsFrame(now)) app.draw(surf->getCanvas(), 1280, 820, 1, now); };  // engineReady: what the window does when the engine wakes it
  auto settle = [&] { for (int i = 0; i < 20; ++i) frame(); };
  settle();
  const std::string why = rebuild::build(app, P, kSr);
  settle();
  check(why.empty(), "built in the app " + why);
  song::Song* s = app.arrangement()->song();
  size_t mine = 0, muted = 0;
  if (s)
    for (auto& t : s->tracks) {
      std::printf("     track %s%s, %zu clips\n", t.name.c_str(), t.mute ? " (muted)" : "", t.clips.size());
      mine += !t.clips.empty();
      muted += t.mute && !t.clips.empty();
    }
  check(s && s->tracks.size() == mine && mine == P.parts.size() + P.notes.size() && muted == P.notes.size(), "audio tracks and muted note tracks");
  if (s) {
    exact(app, frame, T.mix, P, "the made song at 48 kHz");
    // ---- the drum kit made of the song's own hits, played by the real engine against the drum part
    int kit = -1;
    for (size_t i = 0; i < s->tracks.size(); ++i)
      if (s->tracks[i].name == "Drum Kit") kit = (int)i;
    check(kit >= 0 && !P.kit.pads.empty(), "a drum kit with pads from the song");
    std::string pads;
    for (auto& p : P.kit.pads) pads += p.name + ", ";
    check(pads.find("Kick") != std::string::npos && pads.find("Hat") != std::string::npos, "kick and hat on their own pads: " + pads);
    std::printf("     %zu pads, %zu hits, the plan's own figure %.0f %%\n", P.kit.pads.size(), P.kit.notes.size(), P.kit.closeness * 100);
    if (kit >= 0) {
      std::vector<bool> was;
      for (auto& t : s->tracks) was.push_back(t.mute);
      for (size_t i = 0; i < s->tracks.size(); ++i) s->setTrackFlag((int)i, "mute", (int)i != kit);
      const ai::Audio got = render(app, frame, P, T.mix.sr);
      const rebuild::Part* d = nullptr;
      for (auto& p : P.parts)
        if (p.key == "drums") d = &p;
      ai::Audio cut = got;
      for (auto& c : cut.ch) c.resize(P.frames, 0.f);
      score("drum kit", d && got.frames() ? rebuild::closeness(d->audio, cut) : 0, kFloor.kit);
      double a = 0, b = 0;
      for (size_t i = 0; d && i < P.frames; ++i) { a += (double)d->audio.ch[0][i] * d->audio.ch[0][i]; b += (double)cut.ch[0][i] * cut.ch[0][i]; }
      std::printf("     kit level against the drum part: %+.1f dB\n", 10 * std::log10((b + 1e-12) / (a + 1e-12)));
      check(std::fabs(10 * std::log10((b + 1e-12) / (a + 1e-12))) < .5, "the kit plays at the level of the drum part");
      for (size_t i = 0; i < s->tracks.size(); ++i) s->setTrackFlag((int)i, "mute", was[i]);
      bool done = false, ok = false;
      rebuild::playDevices(app, P, T.mix.sr, [&](bool o, std::string why) { done = true; ok = o; if (!o) std::printf("     %s\n", why.c_str()); });
      int other = -1;  // another track turned down while the kit is rendered: that must not get into the leftover
      for (size_t i = 0; i < s->tracks.size(); ++i)
        if (s->tracks[i].name == "Bass") other = (int)i;
      s->setTrackNum(other, "vol", .5);
      for (int i = 0; i < 40000 && !done; ++i) { frame(.02); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
      s->setTrackNum(other, "vol", 1);
      check(ok && !s->tracks[(size_t)kit].mute, "the kit is on, with its leftover");
      exact(app, frame, T.mix, P, "the song with the drum kit playing");
      {  // saved and opened again, the kit playing: still the file
        std::string e, a;
        check(s->save(out + "/again.421", e), "saves " + e);
        std::unique_ptr<song::Song> r = app.arrangement()->read(out + "/again.421", e, a);
        check(r && app.arrangement()->openSong(std::move(r)), "opens again " + e + a);
        settle();
        s = app.arrangement()->song();
        exact(app, frame, T.mix, P, "the song saved and opened again, the kit playing,");
      }
      check(rebuild::swapDevices(app) && s->tracks[(size_t)kit].mute, "swap back to the drum audio");
      s->undo();
      check(!s->tracks[(size_t)kit].mute, "one Undo takes the swap back");
      exact(app, frame, T.mix, P, "the song after that Undo");
      check(rebuild::swapDevices(app), "and swap again");
      exact(app, frame, T.mix, P, "the song on its drum audio again");
    }
  }
  // ---- a file at 44.1 kHz, and any song given with --song (split by the built-in sketch)
  auto round = [&](const ai::Audio& mix, std::vector<rebuild::Part> parts, const std::string& what) {
    const rebuild::Plan Q = rebuild::plan(mix, std::move(parts));
    std::printf("     %s: %.1f BPM, %d bars, %zu sections, pad %zu\n", what.c_str(), Q.bpm, Q.bars, Q.sections.size(), Q.pad);
    for (auto& x : Q.sections) std::printf("     section %s: bar %d, %d bars\n", x.name.c_str(), x.bar + 1, x.bars);
    const std::string no = rebuild::build(app, Q, mix.sr);
    settle();
    check(no.empty(), what + " built " + no);
    for (auto& p : Q.parts) {
      float peak = 0;
      for (auto& ch : p.audio.ch)
        for (float v : ch) peak = std::max(peak, std::fabs(v));
      std::printf("     %s: part %s peaks at %.2f\n", what.c_str(), p.name.c_str(), peak);
    }
    if (!Q.kit.pads.empty()) {
      std::string pads;
      for (auto& p : Q.kit.pads) pads += p.name + ", ";
      std::printf("     %s: pads %s%zu hits, %.0f %%\n", what.c_str(), pads.c_str(), Q.kit.notes.size(), Q.kit.closeness * 100);
      bool done = false, ok = false;
      rebuild::playDevices(app, Q, mix.sr, [&](bool o, std::string why) { done = true; ok = o; if (!o) std::printf("     %s\n", why.c_str()); });
      for (int i = 0; i < 40000 && !done; ++i) { frame(.02); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
      check(ok, what + ": the drum kit is on");
    }
    if (!Q.kit.pads.empty() && what != "your song") {  // another song opened while it works: that one is not touched (seven tabs at most)
      check(rebuild::build(app, Q, mix.sr).empty(), what + " built once more");
      settle();
      bool done = false, ok = true;
      rebuild::playDevices(app, Q, mix.sr, [&](bool o, std::string) { done = true; ok = o; });
      app.newSong("empty", 120);
      const size_t had = app.arrangement()->song()->tracks.size();
      for (int i = 0; i < 40000 && !done; ++i) { frame(.02); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
      check(done && !ok && app.arrangement()->song()->tracks.size() == had, what + ": the other song is left alone");
      check(rebuild::build(app, Q, mix.sr).empty(), what + " built again");
      settle();
    }
    {
      int got = -1;
      rebuild::matchPresets(app, Q, mix.sr, [&](int n) { got = n; });
      for (int i = 0; i < 24000 && got < 0; ++i) { frame(.02); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
      std::string names;
      for (auto& t : app.arrangement()->song()->tracks)
        if (t.name.find("notes: ") != std::string::npos) names += t.name + "; ";
      check(got >= 1, what + ": closest presets: " + names);
    }
    const auto t0 = std::chrono::steady_clock::now();
    exact(app, frame, mix, Q, what);
    std::printf("     render took %.0f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  };
  {
    kSr = 44100;
    const Truth U = make();
    round(U.mix, U.parts, "the made song at 44.1 kHz");
  }
  if (!song.empty()) {
    ai::Audio a;
    std::string e;
    files::Pcm pcm;
    check(files::readAudio(song, pcm, e), "reads " + song + " " + e);
    a.sr = pcm.sr;
    a.ch = {pcm.L, pcm.R.empty() ? pcm.L : pcm.R};
    std::vector<ai::Audio> st;
    const std::atomic<bool> cancel{false};
    const ai::StemModel* m = ai::stemModel("quick");
    ai::Audio at44 = a.sr == 44100 ? a : ai::resample(a, 44100);
    ai::StemSplitter::quick(at44, {}, st, cancel);
    std::vector<rebuild::Part> parts;
    for (size_t i = 0; m && i < st.size() && i < m->stems.size(); ++i)
      if (st[i].frames()) {
        std::string key = m->stems[i];
        for (char& c : key) c = (char)std::tolower((unsigned char)c);
        parts.push_back({key, m->stems[i], 0xff4cc9f0, a.sr == 44100 ? st[i] : ai::resample(st[i], a.sr)});
      }
    rebuild::toGrid(a);
    round(a, std::move(parts), "your song");
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
