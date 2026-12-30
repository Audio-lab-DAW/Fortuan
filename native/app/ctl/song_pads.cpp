// Fortuan Native: a song played from the pads (see song_pads.h).
#include "ctl/song_pads.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

#include "clipfx/audio.h"
#include "frame/json.h"

namespace fn::ctl {
namespace fs = std::filesystem;
using frame::Json;
using perform::Loop;

static std::string text(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }

static Json readJson(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return Json::parse(std::string(std::istreambuf_iterator<char>(f), {}));
}

std::shared_ptr<const Loop> readPadSong(const std::string& folder, std::string& err) {
  const fs::path dir = fs::u8path(folder);
  const Json s = readJson(dir / "song.json");
  const Json *at = s.find("loop"), *stems = s.find("stems"), *slices = s.find("slices"), *sections = s.find("sections");
  auto fail = [&](const std::string& t) { err = t; return nullptr; };
  if (!at || !stems || !slices || !sections || sections->a.empty() || stems->a.empty()) return fail("song.json can't be read");
  static const char* kinds[] = {"kick", "snare", "hat", "perc", "bass", "chord", "lead", "vocal", "fx"};
  auto kind = [&](const Json& j) { const std::string k = j.get("kind"); for (int i = 0; i < 9; ++i) if (k == kinds[i]) return i; return 8; };
  auto out = std::make_shared<Loop>();
  auto a = std::make_shared<perform::Stems>();
  out->name = s.get("name", text(dir.filename()));
  a->rate = at->getNum("sr", 44100);
  a->frames = (long long)at->getNum("samples");
  a->pre = (long long)at->getNum("preSamples");
  a->lead = (int)at->getNum("leadSamples");
  out->song.bpm = s.getNum("bpm", 120);
  out->song.len = sections->a[0].getNum("to") - sections->a[0].getNum("from");
  if (a->frames <= 0 || a->rate < 8000 || out->song.len <= 0 || out->song.bpm < 20 || stems->a.size() > (size_t)perform::Stage::STEMS) return fail("song.json can't be used");
  auto sound = [&](const std::string& file, perform::Sound& to) {
    clipfx::Buf b;
    if (file.empty() || !clipfx::readWav(text(dir / fs::u8path(file)), b) || b.ch.empty() || std::fabs(b.sr - a->rate) > .5) return false;
    to.l = std::move(b.ch[0]);
    if (b.ch.size() > 1) to.r = std::move(b.ch[1]);
    return true;
  };
  auto hold = [](const Json& j, int& h0, int& h1, bool& alike) {
    const Json* h = j.find("hold");
    if (!h || h->a.size() < 3) return false;
    h0 = (int)h->a[0].num(); h1 = (int)h->a[1].num(); alike = h->a[2].num() >= .6;
    return h1 > h0;
  };
  for (auto& x : stems->a) {
    a->stem.emplace_back();
    out->stemNames.push_back(x.get("id"));
    if (!sound(x.get("file"), a->stem.back())) return fail(x.get("file") + " can't be read");
  }
  for (auto& x : slices->a) {
    perform::Slice c;
    c.id = (int)x.getNum("id");
    c.stem = (int)(std::find(out->stemNames.begin(), out->stemNames.end(), x.get("stem")) - out->stemNames.begin());
    if (c.stem == (int)out->stemNames.size()) return fail("song.json has a part without a sound");
    c.kind = kind(x); c.note = (int)x.getNum("note", -1);
    c.at = x.getNum("from"); c.len = x.getNum("to") - c.at; c.gain = (float)x.getNum("gain", 1);
    out->song.slices.push_back(c);
    perform::Stems::Hold h;
    h.slice = c.id;
    if (hold(x, h.a, h.b, h.alike)) a->holds.push_back(h);
  }
  for (const Json v = readJson(dir / "variations.json"); auto& x : v.a) {  // a missing one is no reason to refuse the song
    perform::Sound y;
    if (!sound(x.get("file"), y)) continue;
    hold(x, y.hold0, y.hold1, y.alike);
    out->varied.push_back({(int)x.getNum("id"), (int)x.getNum("of"), (float)x.getNum("amount")});
    a->varied.push_back({out->varied.back().id, std::move(y)});
  }
  std::sort(a->holds.begin(), a->holds.end(), [](auto& p, auto& q) { return p.slice < q.slice; });
  std::sort(a->varied.begin(), a->varied.end(), [](auto& p, auto& q) { return p.first < q.first; });
  out->stems = a;
  if (!perform::Set::make(out->stems, out->song, {}, out->varied, 8, 8)) return fail("the parts do not fit the song");
  return out;
}

std::vector<std::string> SongPads::songs() const {
  std::vector<std::string> r;
  std::error_code ec;
  if (!fDir.empty())
    for (auto& e : fs::directory_iterator(fs::u8path(fDir), ec))
      if (fs::exists(e.path() / "song.json", ec)) r.push_back(text(e.path()));
  std::sort(r.begin(), r.end());
  return r;
}

void SongPads::show(bool on) {
  if (on == fOn) return;
  fOn = on;
  if (on) {
    if (!fTold && sounds) { fTold = true; sounds(fDeck); }
    if (!ready() && !loading()) choose(fAt);
  } else {
    fDeck->play(false);
  }
  if (routed) routed();
}

void SongPads::choose(int i) {
  const auto all = songs();
  if (all.empty()) { fErr = "No song yet"; return; }
  fAt = ((i % (int)all.size()) + (int)all.size()) % (int)all.size();
  open(all[(size_t)fAt]);
}
void SongPads::open(const std::string& folder) {
  if (loading()) return;
  fDeck->play(false);
  fErr.clear();
  fRead = std::async(std::launch::async, [folder] {
    std::string err;
    auto l = readPadSong(folder, err);
    return std::make_pair(std::move(l), err);
  });
}

void SongPads::learned() {
  fKnown = {};
  const auto& l = fDeck->learned();
  const auto& loop = fDeck->loop();
  if (!loop) return;
  for (auto& k : l.links) {
    if (k.pad < 0 || k.pad >= 64) continue;
    Known& to = fKnown[(size_t)k.pad];
    to.linked = true; to.sure = k.sure; to.stem = k.stem;
    for (auto& s : loop->song.slices) {
      if (std::find(k.slices.begin(), k.slices.end(), s.id) == k.slices.end()) continue;
      to.at.push_back(s.at);
      if (to.stem < 0) to.stem = s.stem;
    }
  }
  for (auto& f : perform::freePads(l, 8, 8)) {
    Known& to = fKnown[(size_t)f.pad];
    to.ring = f.ring; to.stem = fKnown[(size_t)f.lead].stem;
  }
}

bool SongPads::tick() {
  bool news = false;
  if (fRead.valid() && fRead.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto [l, err] = fRead.get();
    fErr = err;
    if (l) { fDeck->load(std::move(l)); fDeck->follow(fFollow); fDeck->reach(fReach); fDeck->band(fBand); fDeck->rescue(fRescue); fSaid = {}; }
    learned();
    if (routed) routed();
    news = true;
  }
  if (fDeck->tick()) { learned(); news = true; }
  for (auto& h : fDeck->heard()) if (h.pad >= 0 && h.pad < 64) { fSaid[(size_t)h.pad] = h; news = true; }
  return news;
}

SongPads::Pad SongPads::pad(int i, double sinceHit) const {
  const Known& k = fKnown[(size_t)i];
  const auto& said = fSaid[(size_t)i];
  const auto& loop = fDeck->loop();
  if (!loop) return {};
  int stem = k.stem;
  if (said.slice >= 0 && sinceHit < .12)
    for (auto& s : loop->song.slices) if (s.id == said.slice) stem = s.stem;
  if (sinceHit < .12) return {!fDeck->learning() && said.kind == perform::Plays::Nothing ? Says::OffSong : Says::Now, 1, stem};
  if (fDeck->learning()) return k.linked ? Pad{Says::Learning, k.sure, stem} : sinceHit < 8 ? Pad{Says::Heard, 1, -1} : Pad{};
  if (k.linked) {
    if (fDeck->playing()) {
      const double len = loop->song.len, now = std::floor(fDeck->beat() * 2) / 2;
      for (int ahead = 1; ahead < 3; ++ahead) {  // the half beat that comes, and the one after it
        const double from = std::fmod(now + .5 * ahead, len);
        for (double x : k.at) if (x >= from - 1e-6 && x < from + .5 - 1e-6) return {Says::Next, 1.f / (float)ahead, stem};
      }
    }
    return {Says::Linked, k.sure, stem};
  }
  return k.ring && k.ring <= fDeck->open() ? Pad{Says::Variation, 1, stem} : Pad{};
}

int SongPads::dialOf(perform::Macro m) const {
  for (int d = 0; d < perform::kMacroDials; d++) if (slot(d, (int)m & 1) == m) return d;
  return 0;
}
void SongPads::put(int dial, int row, perform::Macro m) {
  const auto was = slot(dial, row);
  if (was == m || ((int)m & 1) != row) return;
  auto& x = fDeck->macros();
  const bool a = x.on(was), b = x.on(m);
  fSlot[(size_t)dialOf(m)][(size_t)row] = was;
  fSlot[(size_t)dial][(size_t)row] = m;
  x.on(m, a);
  x.on(was, b);
}

const char* SongPads::dialName(int i) { static const char* n[] = {"Follow", "Vary", "Backing", "Takeover"}; return n[i & 3]; }
std::string SongPads::dialText(int i) const {
  switch (i) {
    case 0: return fFollow < .005f ? "Grid" : std::fabs(fFollow - 1) < .005f ? "Player" : std::to_string((int)std::lround(fFollow * 100)) + "%";
    case 1: return std::to_string((int)std::lround(fReach * 100)) + "%";
    case 2: return fBand ? "On" : "Off";
    default: return fRescue ? "On" : "Off";
  }
}
void SongPads::follow(float f) { fFollow = std::clamp(f, 0.f, 2.f); fDeck->follow(fFollow); }
void SongPads::turn(int i, int c) {
  if (i == 0) follow(fFollow + .02f * (float)c);
  if (i == 1) {  // five steps
    fClicks += c;
    if (const int go = fClicks / 6) { fClicks -= go * 6; fReach = std::clamp(fReach + .25f * (float)go, 0.f, 1.f); fDeck->reach(fReach); }
  }
  if (i == 2) { fBand = c > 0; fDeck->band(fBand); }
  if (i == 3) { fRescue = c > 0; fDeck->rescue(fRescue); }
}

}  // namespace fn::ctl
