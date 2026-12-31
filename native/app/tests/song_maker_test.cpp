// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a song file -> a loop for the pads (ctl/song_maker.h), with made-up songs whose speed, first beat and parts are known.
//   fortuan_native_song_maker_test                         the checks
//   fortuan_native_song_maker_test <song> <folder> [start] a real one, split by the app's own model (private audio stays here)
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>

#include "ai/ai.h"
#include "ai/stems.h"
#include "ai/unmix.h"
#include "ctl/song_maker.h"
#include "ctl/song_pads.h"
#include "samples/library.h"

using namespace fn;
namespace fs = std::filesystem;
static int gFails = 0, gChecks = 0;
static void check(bool c, const std::string& w) { ++gChecks; gFails += !c; std::printf("%s %s\n", c ? "ok  " : "FAIL", w.c_str()); }

struct Made { ai::Audio mix; std::vector<ai::Audio> stems; };
static Made made(double bpm, double first, double secs, bool kicks) {
  Made m;
  const double R = 44100, beat = R * 60 / bpm;
  const auto N = (size_t)(secs * R);
  auto none = [&] { ai::Audio a; a.sr = R; a.ch.assign(2, std::vector<float>(N, 0)); return a; };
  m.mix = none();
  for (int i = 0; i < 4; ++i) m.stems.push_back(none());
  std::mt19937 g(5);
  std::uniform_real_distribution<float> u(-1, 1);
  auto put = [&](int s, double at, double len, auto f) {
    for (long long i = 0; i < (long long)len; ++i) { const long long k = std::llround(at) + i; if (k >= 0 && k < (long long)N) { const float v = f((double)i); for (auto& c : m.stems[(size_t)s].ch) c[(size_t)k] += v; } }
  };
  for (int b = 0; first + b * beat < (double)N; ++b) {
    const double at = first + b * beat;
    if (kicks) put(0, at, .3 * beat, [&](double i) { return (float)(.5 * std::exp(-i / 3500) * std::sin(2 * 3.14159265 * (50 * i / R + 8 * (1 - std::exp(-i / 700)) * 700 / R * 6))); });
    put(0, at + beat / 2, .2 * beat, [&](double i) { return (float)(.12 * std::exp(-i / 900)) * u(g); });
    for (int q = 0; q < 4; ++q) put(1, at + q * beat / 4, .24 * beat, [&](double i) { return (float)(.2 * std::min(1., i / 200) * std::min(1., (.24 * beat - i) / 300) * std::sin(2 * 3.14159265 * 55 * std::pow(2, (b / 4 % 4) / 12.) * i / R)); });
    put(2, at, .98 * beat, [&](double i) { return (float)(.06 * std::min({1., i / 400, (.98 * beat - i) / 400}) * (std::sin(i * .0313 * (1 + b % 3 * .125)) + std::sin(i * .0470))); });
  }
  for (size_t c = 0; c < 2; ++c) for (size_t i = 0; i < N; ++i) { float s = 0; for (auto& x : m.stems) s += x.ch[c][i]; m.mix.ch[c][i] = s; }
  return m;
}

static bool aReal(int argc, char** argv) {
  smp::Pcm p;
  std::string err;
  if (!smp::decodeFile(argv[1], p, 1200, &err)) { std::printf("can't read it: %s\n", err.c_str()); return false; }
  ai::Audio a;
  a.sr = p.sr; a.ch = {p.L, p.R};
  a = ai::resample(a, 44100);
  auto http = ai::makePlatformHttp();
  ai::ModelStore store((fs::temp_directory_path() / "fn-models").string(), http.get());
#if defined(__APPLE__)
  ai::StemSplitter sp(store, "mac-arm64");
#elif defined(_WIN32)
  ai::StemSplitter sp(store, "win-x64");
#else
  ai::StemSplitter sp(store, "linux-x64");
#endif
  std::atomic<bool> stop{false};
  auto t0 = std::chrono::steady_clock::now();
  auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
  double splitAt = 0;
  ctl::SongGrid g;
  ctl::SongCut cut{fs::path(argv[2]).filename().string(), argc > 3 ? std::atof(argv[3]) : -1};
  const bool ok = ctl::makePadSong(a, cut, argv[2], [&](const ai::Audio& in, std::vector<ai::Audio>& out, std::string& e) {
    ai::SplitWant w; w.key = "n4";
    ai::SplitResult r;
    const double s = secs();
    if (!sp.split(w, in, r, [](const ai::SplitProgress&) {}, stop, e)) return false;
    splitAt = secs() - s;
    out = std::move(r.stems);
    return true;
  }, nullptr, stop, g, err);
  std::printf("%s %s: %.3f bpm, bar 1 at %.3f s, %d bars, kick %.1f; %.0f s, of these the split %.0f s\n", ok ? "ok" : "FAIL", err.c_str(), g.bpm, g.first / 44100, g.bars, g.steady, secs(), splitAt);
  return ok && ctl::readPadSong(argv[2], err);
}

int main(int argc, char** argv) {
  if (int code = 0; ai::splitChild(argc, argv, code)) return code;
  if (argc > 2) return aReal(argc, argv) ? 0 : 1;
  const std::string dir = (fs::temp_directory_path() / "fn-song-maker").string();
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  std::atomic<bool> stop{false};
  int k = 0;
  for (auto [bpm, first, secs, start, kicks] : {std::tuple{127., 9000., 40., -1., true}, {93.37, 20011., 45., 14., true}, {174., 500., 30., 9., true}, {120., 3000., 40., 10., false}, {128., 3000., 14., -1., true}}) {
    const Made m = made(bpm, first, secs, kicks);
    const std::string to = dir + "/song" + std::to_string(++k), who = std::to_string(bpm).substr(0, 6) + " bpm" + (kicks ? "" : ", no kick") + (secs < 20 ? ", short" : "");
    ctl::SongGrid g;
    std::string err;
    long long from = 0;
    const bool ok = ctl::makePadSong(m.mix, {"Song \"1\"", start}, to, [&](const ai::Audio& in, std::vector<ai::Audio>& out, std::string&) {
      for (from = 0; !std::equal(in.ch[0].begin() + 5000, in.ch[0].begin() + 9000, m.mix.ch[0].begin() + from + 5000, [](float a, float b) { return std::fabs(a - b) < 1e-4f; }); ++from) {}  // which piece it is
      for (auto& s : m.stems) { ai::Audio a; a.sr = 44100; for (auto& c : s.ch) a.ch.emplace_back(c.begin() + from, c.begin() + from + (long)in.frames()); out.push_back(std::move(a)); }
      return true;
    }, nullptr, stop, g, err);
    check(ok, who + ": a loop " + err);
    if (!ok) continue;
    const double beat = 44100 * 60 / bpm, off = std::remainder(g.first - first, beat);
    check(std::fabs(g.bpm - bpm) < .02, "  its speed: " + std::to_string(g.bpm));
    if (kicks) check(std::fabs(off) < 60, "  bar 1 begins on a beat (" + std::to_string(off) + " samples beside it)");
    check(start < 0 || std::fabs(g.first / 44100 - start) < beat / 44100, "  where it was asked for");
    const auto l = ctl::readPadSong(to, err);
    check(l && l->stems, "  the pads can read it " + err);
    if (!l) continue;
    long long wrong = 0;
    const auto& a = *l->stems;
    for (long long i = 0; i < a.frames; ++i) {
      float s = 0;
      for (auto& x : a.stem) s += x.l[(size_t)(a.pre + i)];
      wrong += std::lround(s * 32768) != std::lround(m.mix.ch[0][(size_t)(std::llround(g.first) + i)] * 32768);
    }
    // (the first sample is the piece's own rounding: it may lie one beside)
    if (wrong) { wrong = a.frames; for (int d = -1; d <= 1; ++d) { long long w = 0; for (long long i = 0; i < a.frames; ++i) { float s = 0; for (auto& x : a.stem) s += x.l[(size_t)(a.pre + i)]; w += std::lround(s * 32768) != std::lround(m.mix.ch[0][(size_t)(std::llround(g.first) + d + i)] * 32768); } wrong = std::min(wrong, w); } }
    check(wrong == 0, "  its parts are the song, sample for sample (" + std::to_string(wrong) + " wrong of " + std::to_string(a.frames) + ")");
    check(l->varied.size() > l->song.slices.size(), "  " + std::to_string(l->song.slices.size()) + " parts, " + std::to_string(l->varied.size()) + " variations");
    float top = 0;
    bool finite = true;
    for (auto& [id, v] : a.varied) for (float x : v.l) finite &= std::isfinite(x), top = std::max(top, std::fabs(x));
    check(finite && top < 1.6f, "  no variation is far louder than the song (" + std::to_string(top) + ")");
    int notes = 0, right = 0;
    for (auto& s : l->song.slices) if (s.kind == 4 && s.note >= 0) ++notes, right += s.note >= 33 && s.note <= 36;
    check(notes == g.bars * 16 && right > notes * 9 / 10, "  the bass notes are heard (" + std::to_string(right) + " of " + std::to_string(notes) + ")");
  }
  {
    ctl::SongGrid g;
    std::string err;
    const Made m = made(120, 0, 6, true);
    const bool ok = ctl::makePadSong(m.mix, {"x"}, dir + "/no", [](auto&, auto&, auto&) { return false; }, nullptr, stop, g, err);
    check(!ok && !err.empty() && !fs::exists(dir + "/no"), "six seconds are refused: " + err);
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
