// Fortuan Native: a song played from the Push (ctl/song_pads.h, ctl/push1_song.cpp): from the MIDI message to the samples, with a
// made-up loop. FN_PAD_SONG=<folder> runs the same with a real one (private audio, never in the repository).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <utility>

#include "clipfx/audio.h"
#include "ctl/hub.h"
#include "ctl/push1.h"
#include "ctl/song_pads.h"

namespace fs = std::filesystem;
using namespace fn;
using namespace fn::ctl;

static std::string madeSong(const fs::path& dir) {
  fs::create_directories(dir);
  const int beat = 22050, frames = beat * 8;
  clipfx::Buf kick, bass, var;
  kick.sr = bass.sr = var.sr = 44100;
  kick.ch.assign(2, std::vector<float>((size_t)frames)); bass = kick;
  var.ch.assign(2, std::vector<float>((size_t)beat));
  std::string slices;
  for (int b = 0; b < 8; ++b) {
    for (int i = 0; i < beat; ++i) {
      const double t = i / 44100.;
      const float k = (float)(.6 * std::sin(330 * t) * std::exp(-t * 14)), s = i < beat / 2 ? 0 : (float)(.3 * std::sin((400 + 30 * b) * (t - .25)) * std::exp(-(t - .25) * 4));
      for (int c = 0; c < 2; ++c) { kick.ch[(size_t)c][(size_t)(b * beat + i)] = k; bass.ch[(size_t)c][(size_t)(b * beat + i)] = s; if (!b) var.ch[(size_t)c][(size_t)i] = -k; }
    }
    const std::string at = std::to_string(b), half = at + ".5", next = std::to_string(b + 1);
    slices += std::string(b ? "," : "") + "{\"id\":" + std::to_string(3 * b) + ",\"stem\":\"kick\",\"from\":" + at + ",\"to\":" + next + ",\"note\":null,\"kind\":\"kick\",\"gain\":0.6,\"hold\":null}" +
              ",{\"id\":" + std::to_string(3 * b + 1) + ",\"stem\":\"bass\",\"from\":" + at + ",\"to\":" + half + ",\"note\":null,\"kind\":\"bass\",\"gain\":0.0,\"hold\":null}" +
              ",{\"id\":" + std::to_string(3 * b + 2) + ",\"stem\":\"bass\",\"from\":" + half + ",\"to\":" + next + ",\"note\":33,\"kind\":\"bass\",\"gain\":0.3,\"hold\":[100,900,0.9]}";
  }
  clipfx::writeWav((dir / "kick.wav").string(), kick);
  clipfx::writeWav((dir / "bass.wav").string(), bass);
  clipfx::writeWav((dir / "v.wav").string(), var);
  std::ofstream(dir / "song.json") << "{\"bpm\":120,\"loop\":{\"samples\":" << frames << ",\"preSamples\":0,\"leadSamples\":0,\"sr\":44100},\"sections\":[{\"id\":\"A\",\"from\":0,\"to\":8}],"
                                   << "\"stems\":[{\"id\":\"kick\",\"file\":\"kick.wav\"},{\"id\":\"bass\",\"file\":\"bass.wav\"}],\"slices\":[" << slices << "]}";
  std::ofstream(dir / "variations.json") << "[{\"id\":1000,\"of\":0,\"file\":\"v.wav\",\"kind\":\"kick\",\"amount\":0.5,\"hold\":null},{\"id\":1001,\"of\":0,\"file\":\"gone.wav\",\"kind\":\"kick\",\"amount\":0.7,\"hold\":null}]";
  return dir.string();
}

void songPadsChecks(Model& model, const std::string& out, const std::function<void(bool, const std::string&)>& check) {
  const char* own = std::getenv("FN_PAD_SONG");
  const std::string dir = own ? own : madeSong(fs::path(out) / "made song");
  double now = 1;
  auto vm = std::make_unique<VirtualMidi>();
  VirtualMidi& m = *vm;
  Hub hub(std::move(vm), model, nullptr, [&] { return now; });
  m.plug({"in:p1", "Ableton Push Live Port", "Ableton", true, false}, {"out:p1", "Ableton Push Live Port", "Ableton", false, false});
  Push1* p = hub.push();
  check(p != nullptr, "song on the pads: a Push");
  if (!p) return;
  SongPads& s = hub.songPads();
  auto cc = [&](int n, int v) { m.inject("in:p1", {0xB0, (uint8_t)n, (uint8_t)v}); };
  auto press = [&](int n) { cc(n, 127); cc(n, 0); };
  auto pad = [&](int i) { m.inject("in:p1", {0x90, (uint8_t)(36 + i), 100}); m.inject("in:p1", {0x80, (uint8_t)(36 + i), 0}); };
  cc(p1::Shift, 127); press(p1::User); cc(p1::Shift, 0);
  check(p->songOn() && p->lcd()[2].find("No song yet") != std::string::npos, "Shift + User opens it; without a song it says so");
  s.open(dir);
  for (int i = 0; i < 2000 && s.loading(); ++i) { s.tick(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
  hub.tick();
  hub.appChanged();
  check(s.ready(), "the loop is read (" + s.error() + ")");
  if (!s.ready()) return;
  const auto loop = s.deck().loop();
  const auto& a = *loop->stems;
  const int turn = (int)a.frames;
  std::vector<float> L, R;
  // seconds of sound in blocks of 64, what is due is played just before it would sound; the app looks 25 times a second
  auto run = [&](double turns, const std::vector<std::pair<double, int>>& at) {
    const double fpb = a.rate * 60 / loop->song.bpm;
    const int frames = (int)(turns * turn) / 64 * 64;
    L.assign((size_t)frames, 0); R = L;
    size_t k = 0;
    double next = now;
    for (int i = 0; i < frames; i += 64) {
      while (k < at.size() && at[k].first * fpb <= i + 32) pad(at[k++].second);
      s.deck().mix(&L[(size_t)i], &R[(size_t)i], 64, a.rate, 0);
      now += 64 / a.rate;
      if (now >= next) { next = now + .04; hub.tick(); }
    }
  };
  // the hand: one pad per part and kind (a note of its own does not get one)
  std::map<std::pair<int, int>, int> of;
  std::vector<std::pair<double, int>> hand;
  static const int places[] = {0, 1, 9, 2, 16, 17, 18, 24};
  for (int round = 0; round < 2; ++round)
    for (auto& x : loop->song.slices) {
      if (x.gain < .03f) continue;
      const auto key = std::make_pair(x.stem, x.kind);
      if (!of.count(key)) { const int n = (int)of.size(); of[key] = places[n & 7]; }
      hand.push_back({x.at + round * loop->song.len, of[key]});
    }
  std::sort(hand.begin(), hand.end());
  hand.erase(std::unique(hand.begin(), hand.end()), hand.end());
  auto differ = [&](int from, bool say = false) {
    int n = 0, a0 = -1, a1 = 0;
    float most = 0;
    for (int i = from; i < std::min((int)L.size(), turn - 200); ++i) {
      float l = 0, r = 0;
      for (auto& x : a.stem) { l += x.l[(size_t)(a.pre + i)]; r += (x.r.empty() ? x.l : x.r)[(size_t)(a.pre + i)]; }
      if (l == L[(size_t)i] && r == R[(size_t)i]) continue;
      ++n; most = std::max({most, std::fabs(l - L[(size_t)i]), std::fabs(r - R[(size_t)i])});
      if (say && (a0 < 0 || i > a1 + 100)) std::printf("     differs from beat %.4f\n", i / (a.rate * 60 / loop->song.bpm));
      if (a0 < 0) a0 = i;
      a1 = i;
    }
    if (say && n) std::printf("     by at most %g, to beat %.4f\n", most, a1 / (a.rate * 60 / loop->song.bpm));
    return n;
  };
  press(p1::Play);
  check(s.deck().playing(), "Play starts the loop");
  m.sent.clear();
  run(2, hand);
  const double secs = 2. * turn / a.rate;
  int lights = 0;
  for (auto& x : m.sent) lights += x.b.size() == 16;
  check(differ(0) == 0, "while it learns the song is the original, sample for sample (" + std::to_string(differ(0)) + " differ)");
  check(lights / secs < 60, "lights sent while learning: " + std::to_string((int)std::lround(lights / secs)) + " a second");
  s.tick();
  check(s.deck().hits() == hand.size(), "every hit on the Push arrives once: " + std::to_string(s.deck().hits()) + " of " + std::to_string(hand.size()));
  press(p1::Rec);
  check(!s.deck().learning(), "Record: the pads play now");
  const size_t links = s.deck().learned().links.size();
  check(links == of.size(), "pads that got their sound: " + std::to_string(links) + " of " + std::to_string(of.size()));
  press(p1::Play);
  run(.05, {});
  cc(p1::Enc0, 127 - 60);  // Follow to 0: the player is pulled to the song
  s.follow(0);
  press(p1::Play);
  m.sent.clear();
  std::vector<std::pair<double, int>> early = hand;
  for (auto& h : early) h.first -= .02;
  run(1, early);
  lights = 0;
  for (auto& x : m.sent) lights += x.b.size() == 16;
  const int beat = (int)(a.rate * 60 / loop->song.bpm);
  check(differ(beat, true) == 0, "the same pads give the original back (" + std::to_string(differ(beat)) + " samples differ)");
  std::printf("     lights sent while playing: %d a second\n", (int)std::lround(lights / (turn / a.rate)));
  int free = -1;
  for (auto& x : s.deck().learned().shapes) for (auto* v : {&x.holes, &x.around}) for (int i : *v) if (free < 0) free = i;
  check(free >= 0 && s.pad(free, 100).says == SongPads::Says::Variation, "a pad beside the shape is there for variations");
  // other pads: it sounds different, and nothing breaks
  auto other = early;
  for (size_t i = 0; i < other.size(); i += 3) other[i].second = std::max(0, free);
  press(p1::Play); run(.05, {}); press(p1::Play);
  run(1, other);
  float top = 0;
  for (float x : L) top = std::max(top, std::fabs(x));
  check(differ(beat) > 1000 && top <= 1.0001f && top > .1f, "another pad makes a variation (peak " + std::to_string(top) + ")");
  m.inject("in:p1", {0xE0, 0, 64});
  check(p->lcd()[0].find("You play") != std::string::npos, "the screen: " + p->lcd()[0]);
  press(p1::Delete);
  check(s.deck().learning() && s.deck().learned().links.empty(), "Delete forgets");
  press(p1::User);
  check(!p->songOn() && !s.deck().playing(), "User leaves it and it stops");
  run(.05, {});
  check(!s.deck().active(), "then it costs nothing");
}
