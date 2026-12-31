// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/keeper.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "files/audio.h"
#include "sha256.h"
#include "singer/sung_file.h"

namespace fn::singer {
namespace fs = std::filesystem;

namespace {
fs::path P(const std::string& s) { return fs::u8path(s); }

// each note's level: what brings the line to the common one, and on top half of what a soft low note lacks beside the others, as a
// producer would even a voice out
std::vector<float> levelsOf(const std::vector<float>& x, const Line& l) {
  double t = 0, s = 0;
  size_t n = 0;
  std::vector<double> rms;
  for (const Syl& y : l.notes) {
    const size_t a = (size_t)((t + .05) * soulx::kRate), b = std::min(x.size(), (size_t)((t + y.sec) * soulx::kRate));
    if (!y.word.empty()) {
      double q = 0;
      for (size_t i = a; i < b; ++i) q += (double)x[i] * x[i];
      if (b > a) s += q, n += b - a;
      rms.push_back(b > a ? std::sqrt(q / (double)(b - a)) : 0);
    }
    t += y.sec;
  }
  const double all = n ? std::sqrt(s / (double)n) : 0, line = all > 1e-4 ? std::min(12., .5 / all) : 1;
  std::vector<float> o;
  for (double r : rms) o.push_back((float)(line * (r > 1e-4 && all > 1e-4 ? std::clamp(std::sqrt(all / r), .75, 1.9) : 1)));
  return o;
}
bool blank(const std::vector<float>& x) {
  for (float v : x) if (std::fabs(v) > .003f) return false;
  return true;
}
}  // namespace

Keeper::Keeper(std::unique_ptr<Network> net, std::string folder, Host host) : fNet(std::move(net)), fFolder(std::move(folder)), fHost(std::move(host)) {
  setHidden(true);
  std::error_code ec;
  for (fs::directory_iterator i(P(fFolder), ec), e; !ec && i != e; i.increment(ec)) {
    if (i->path().extension() == ".part") { std::error_code no; fs::remove(i->path(), no); }  // an earlier run ended in the middle of a line
    else fKeeps = true;
  }
  trim();
}
Keeper::~Keeper() { *fAlive = false; }

std::string Keeper::fileOf(const std::string& key) const { return fFolder + "/" + key + ".wav"; }

const Keeper::Sound* Keeper::sound(const std::string& key, const Line& line) {
  if (auto i = fSounds.find(key); i != fSounds.end()) return &i->second;
  if (!fKeeps) return nullptr;  // sung before? then it is in the folder
  files::Pcm a;
  std::string err;
  std::error_code ec;
  const std::string f = fileOf(key);
  if (!fs::is_regular_file(P(f), ec) || !files::readAudio(f, a, err) || std::lround(a.sr) != soulx::kRate || a.L.empty()) return nullptr;
  fs::last_write_time(P(f), fs::file_time_type::clock::now(), ec);  // used today: it stays longest
  Sound n;
  n.level = levelsOf(a.L, line);
  n.wav = std::make_shared<const std::vector<float>>(std::move(a.L));
  readSung(f, nullptr, n.pitch);
  return &(fSounds[key] = std::move(n));
}

std::string Keeper::dress(const std::string& track, const fm::Value& inst, const song::TempoMap& tempo, bool live) {
  if (inst.get("vox").get("alg").str() == "sketch") return "";  // the robot effect is meant
  std::vector<Want> W;
  for (Line& l : linesOf(inst, tempo)) { std::string k = l.key(fNet->id()), f = l.shapes.empty() ? k : l.key(fNet->id(), true); W.push_back({std::move(l), std::move(k), std::move(f)}); }
  if (W.empty()) return "";

  const double bps = tempo.first() / 60;
  std::vector<al::shelf::Line> L;
  std::string is;
  auto put = [&](al::shelf::Line l, const std::string& key) {
    char b[160];
    std::snprintf(b, sizeof b, "|%d %.6f %.6f %.6f %.6f", l.part, l.at, l.from, l.to, l.bps);
    is += key + b;
    for (const auto& [t, g] : l.gain) { std::snprintf(b, sizeof b, " %.3f", g); is += b; }
    L.push_back(std::move(l));
  };
  auto lay = [&](const Want& w, const Sound* s, const std::string& key) {
    al::shelf::Line l;
    l.at = w.line.at, l.from = w.line.from, l.to = w.line.to, l.wav = s->wav, l.part = w.line.part, l.bps = bps;
    // the notes' own loudness on top of what the singer made of them, from note to note over 60 ms
    for (size_t i = 0; i < w.line.loud.size(); ++i) {
      const auto& [t, v] = w.line.loud[i];
      if (!l.gain.empty()) l.gain.push_back({std::max(l.gain.back().first, t - .06f), l.gain.back().second});
      l.gain.push_back({t, (i < s->level.size() ? s->level[i] : 1.f) * v / .86f});
    }
    put(std::move(l), key);
  };
  for (const Want& w : W) {
    if (w.free != w.key) sound(w.free, w.line);  // its pitch is shown and needed
    if (const Sound* s = sound(w.key, w.line)) lay(w, s, w.key);
  }
  // a line that is not there yet: what was heard in its place goes on. Not over a line that is there
  const size_t ready = L.size();
  if (const auto t = fTracks.find(track); t != fTracks.end())
    for (const al::shelf::Line& o : t->second.heard) {
      auto over = [&](double from, double to) { return std::min(to, o.to) - std::max(from, o.from); };
      if (std::any_of(L.begin(), L.end(), [&](const al::shelf::Line& l) { return l.part == o.part && over(l.from, l.to) > .05; })) continue;
      Want* at = nullptr;
      for (Want& w : W)
        if (w.line.part == o.part && !fSounds.count(w.key) && over(w.line.from, w.line.to) > .3 * std::min(w.line.to - w.line.from, o.to - o.from)) at = &w, w.old = true;
      if (!at) continue;
      put(o, "old" + std::to_string((uintptr_t)o.wav.get()));
    }
  for (Want& w : W)  // changed, and nothing of it was heard yet (the song was just opened): without the change
    if (const auto f = fSounds.find(w.free); f != fSounds.end() && !w.old && !fSounds.count(w.key)) w.old = true, lay(w, &f->second, w.free);
  if (L.size() > ready) std::stable_sort(L.begin(), L.end(), [](const auto& a, const auto& b) { return a.at < b.at; });

  if (live) {
    Track& T = fTracks[track];
    const bool known = T.seen || !T.lines.empty();
    for (const Want& w : W)
      if (known && std::none_of(T.lines.begin(), T.lines.end(), [&](const Want& o) { return o.key == w.key; })) fEdited[w.key] = ++fEdits;
    T.lines = std::move(W);
    T.heard = L;
    T.tempo = tempo;
    T.seen = true;
  }
  if (L.empty()) return al::shelf::nameOf(0);
  auto set = std::make_unique<al::shelf::Set>();
  set->bps = bps;
  set->lines = std::move(L);
  is += "|" + std::to_string(set->bps);
  set->id = std::stoull(fm::Sha256::hex(is).substr(0, 16), nullptr, 16) | 1;
  const uint64_t id = set->id;
  auto& shelf = al::shelf::Shelf::get();
  if (!shelf.has(id)) {
    if (shelf.count() > 200) shelf.sweep({fSets.end() - (long)std::min<size_t>(16, fSets.size()), fSets.end()});
    if (!shelf.put(std::move(set))) return al::shelf::nameOf(0);
  }
  fSets.erase(std::remove(fSets.begin(), fSets.end(), id), fSets.end());
  fSets.push_back(id);
  return al::shelf::nameOf(id);
}

void Keeper::liveDone() {
  for (auto i = fTracks.begin(); i != fTracks.end();) {
    if (!i->second.seen) i = fTracks.erase(i);
    else { i->second.seen = false; ++i; }
  }
  if (fSets.size() > 64) fSets.erase(fSets.begin(), fSets.end() - 64);  // scenes on their way, renders, a few steps back
  al::shelf::Shelf::get().sweep(fSets);
  size_t held = 0;
  for (auto& [k, s] : fSounds) held += s.wav->size() * 4;
  if (held > 96u << 20) std::erase_if(fSounds, [&](auto& s) { return !wanted(s.first); });
  std::erase_if(fEdited, [&](auto& e) { return !wanted(e.first); });
  std::erase_if(fFailed, [&](auto& e) { return !wanted(e.first); });
  if (!fNow.empty() && !wanted(fNow)) fNet->stop();
  fQuietAt = now() + kSettle;
  if (!fNow.empty() || fAwake || (fNet->here() && next())) look();  // nothing to sing: a song at rest asks for no frames
  if (fHost.shows) fHost.shows();
}

bool Keeper::wanted(const std::string& key) const {
  for (auto& [id, T] : fTracks) for (const Want& w : T.lines) if (w.key == key || w.free == key) return true;
  return false;
}

void Keeper::soon(double in) {
  if (fQuit) return;
  const double t = now() + in;
  if (fDue >= 0 && fDue <= t && fDue > now()) return;  // it wakes before that anyway
  fDue = t;
  wakeAt(t);
}
void Keeper::look() { soon(.02); }

bool Keeper::gaveUp(const Want& w) const {
  for (const std::string* k : {&w.key, &w.free})
    if (auto f = fFailed.find(*k); f != fFailed.end() && f->second >= 2) return true;
  return false;
}
const Keeper::Want* Keeper::next() const {
  const Want* best = nullptr;
  uint64_t edit = 0;
  double away = 0;
  const double at = fHost.beat ? fHost.beat() : 0;
  for (auto& [id, T] : fTracks)
    for (const Want& w : T.lines) {
      if (fSounds.count(w.key)) continue;
      if (gaveUp(w)) continue;
      const auto e = fEdited.find(w.key);
      const uint64_t n = e == fEdited.end() ? 0 : e->second;
      // from the playhead on; what lies behind it comes after everything before it. A line it stands in is still worth it
      const double d = w.line.end > at ? std::max(0., w.line.beat - at) + (w.line.lead ? 0 : 6) : 1e6 + w.line.beat;
      if (!best || n > edit || (n == edit && d < away)) { best = &w; edit = n; away = d; }
    }
  return best;
}

void Keeper::wake(double t) {
  fDue = -1;
  if (fQuit) return;
  if (!fNow.empty()) {
    fNet->poll();  // finished() goes on
    if (!fNow.empty()) soon(kPoll);
    return;
  }
  if (t < fQuietAt - 1e-3) return soon(fQuietAt - t);
  const Want* w = fNet->here() && fNet->broken().empty() ? next() : nullptr;
  const bool wait = w && ((fHost.waits && fHost.waits()) || (!fNet->fast() && fHost.playing && fHost.playing()));  // Stop or power: look() is called
  if (w && !wait) { fIdleAt = -1; return begin(*w); }
  if (!fAwake) return;
  if (fIdleAt < 0) fIdleAt = t + kRest;
  if (t < fIdleAt) return soon(fIdleAt - t);
  fNet->rest();
  fAwake = false;
  fIdleAt = -1;
}

void Keeper::begin(const Want& w) {
  std::error_code ec;
  fs::create_directories(P(fFolder), ec);
  Line line = w.line;
  fNow = w.key;
  if (w.free != w.key) {
    const auto f = fSounds.find(w.free);
    if (f == fSounds.end() || f->second.pitch.empty() || !fs::is_regular_file(P(fileOf(w.free)), ec)) fNow = w.free;  // first as if nothing was changed
    else line.along = shaped(f->second.pitch, line.shapes, line.swing), line.first = fileOf(w.free);
  }
  fAwake = true;
  if (fHost.shows) fHost.shows();
  fNet->sing(line, fileOf(fNow) + ".part", [this, alive = std::weak_ptr<bool>(fAlive), key = fNow](bool ok, const std::string& why) {
    if (!alive.expired()) finished(key, ok, why);
  });
  if (!fNow.empty()) soon(kPoll);
}

void Keeper::finished(const std::string& key, bool ok, const std::string& why) {
  fNow.clear();
  std::error_code ec;
  const fs::path part = P(fileOf(key) + ".part"), file = P(fileOf(key));
  if (ok) {
    files::Pcm a;
    std::string err;
    const Line* l = nullptr;
    for (auto& [id, T] : fTracks) for (const Want& w : T.lines) if (w.key == key || w.free == key) l = &w.line;
    ok = files::readAudio(fileOf(key) + ".part", a, err) && !blank(a.L);
    if (ok) {
      fs::rename(part, file, ec);
      ok = !ec;
      fKeeps = true;
    }
    if (ok && l) {  // still wanted: dress() finds it
      Sound s;
      s.level = levelsOf(a.L, *l);
      s.wav = std::make_shared<const std::vector<float>>(std::move(a.L));
      readSung(fileOf(key), nullptr, s.pitch);
      fSounds[key] = std::move(s);
    }
    if (ok && l && fHost.changed) fHost.changed();
    if (ok && l && !l->shapes.empty() && fSounds[key].pitch.empty()) ok = false;  // no pitch in it to put the changes on
    if (!ok) ++fFailed[key];
  } else if (!why.empty()) ++fFailed[key];
  if (!ok) fs::remove(part, ec);
  if (fHost.shows) fHost.shows();
  look();
}

void Keeper::letGo() {
  fNet->rest();
  fAwake = false;
}
void Keeper::quit() {
  fQuit = true;
  fHost = {};
  letGo();
}

// the folder keeps what was used last
void Keeper::trim() {
  struct F { fs::path p; fs::file_time_type t; uintmax_t n; };
  std::vector<F> all;
  uintmax_t sum = 0;
  std::error_code ec;
  for (fs::directory_iterator i(P(fFolder), ec), e; !ec && i != e; i.increment(ec)) {
    std::error_code no;
    if (i->path().extension() != ".wav") continue;
    all.push_back({i->path(), i->last_write_time(no), i->file_size(no)});
    sum += all.back().n;
  }
  if (sum <= kFolderMB << 20) return;
  std::sort(all.begin(), all.end(), [](const F& a, const F& b) { return a.t < b.t; });
  for (const F& f : all) {
    if (sum <= (kFolderMB << 20) * 3 / 4) break;
    if (fs::remove(f.p, ec)) sum -= f.n;
  }
}

Keeper::State Keeper::state(const std::string& track) const {
  State s;
  bool left = false;
  for (auto& [id, T] : fTracks) {
    if (!track.empty() && id != track) continue;
    for (const Want& w : T.lines) {
      ++s.lines;
      if (fSounds.count(w.key)) { ++s.ready; continue; }
      s.renewing += w.old;
      if (gaveUp(w)) ++s.failed;
      else left = true;
      if (w.key == fNow || w.free == fNow) s.singing = true;
    }
  }
  s.broken = fNet->broken();
  s.missing = s.ready < s.lines && !fNet->here();
  if (left && !s.missing && fNow.empty() && s.broken.empty()) {
    if (fHost.waits && fHost.waits()) s.waits = fHost.why ? fHost.why() : "";
    else if (!fNet->fast() && fHost.playing && fHost.playing()) s.waits = "Stop";
  }
  return s;
}

std::string Keeper::exportNote() const {
  const State s = state();
  const int n = s.lines - s.ready;
  if (n <= 0) return "";
  if (s.missing) return "Vocal is silent until Real Singer is downloaded";
  return n == 1 ? "1 vocal line was not finished yet" : std::to_string(n) + " vocal lines were not finished yet";
}

const Keeper::Want* Keeper::leadAt(const std::string& track, double beat) const {
  const auto t = fTracks.find(track);
  const Want* at = nullptr;
  if (t != fTracks.end()) for (const Want& w : t->second.lines) if (w.line.lead && w.line.beat <= beat + 1e-6 && (!at || w.line.beat > at->line.beat)) at = &w;
  return at;
}
bool Keeper::renews(const std::string& track, double beat) const {
  const Want* at = leadAt(track, beat);
  return at && at->old && !fSounds.count(at->key);
}
std::vector<Keeper::Pitch> Keeper::pitch(const std::string& track, double from, double to) const {
  std::vector<Pitch> o;
  const auto t = fTracks.find(track);
  if (t == fTracks.end()) return o;
  const song::TempoMap& tempo = t->second.tempo;
  for (const Want& w : t->second.lines) {
    if (!w.line.lead || w.line.end < from || w.line.beat > to) continue;
    const auto now = fSounds.find(w.key), free = fSounds.find(w.free);
    Curve c;
    if (now != fSounds.end()) c = now->second.pitch;
    else if (free != fSounds.end()) c = shaped(free->second.pitch, w.line.shapes, w.line.swing);
    if (!c.empty()) c.back() = 0;  // two lines are never joined
    const double at = w.line.at / (tempo.first() / 60);
    for (size_t i = 0; i < c.size(); ++i)
      if (const double b = tempo.beatOf(at + (i + .5) * soulx::kHop / soulx::kRate); b >= from && b <= to) o.push_back({b, c[i]});
  }
  return o;
}
Keeper::Is Keeper::lineIs(const std::string& track, double beat) const {
  const Want* at = leadAt(track, beat);
  if (!at) return Is::None;
  if (fSounds.count(at->key)) return Is::Ready;
  if (at->key == fNow || at->free == fNow) return Is::Singing;
  if (gaveUp(*at)) return Is::Failed;
  return Is::Waiting;
}

}  // namespace fn::singer
