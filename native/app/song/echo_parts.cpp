// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Echo and the song (echo_parts.h).
#include "song/echo_parts.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>

#include "../model/scene.h"
#include "pianoroll/note_ops.h"

namespace fn::song {
using fm::Value;
using fm::scene::Builder;

namespace {
constexpr double kStep = 1. / 24;  // beats
std::string idOf(const Value& v) { return std::string(v.get("id").str()); }

// how loud a recording is on every step between two beats of the song, 0 to 1 (its loudest 30 ms there)
std::vector<float> loudness(const Song& s, const Clip& c, double a, double z) {
  std::vector<float> o((size_t)std::max(0.0, std::ceil((z - a) / kStep - 1e-6)), 0.f);
  const auto pk = s.peaks.find(c.buf);
  if (pk == s.peaks.end() || pk->second.sr <= 0) return o;
  const Peaks& P = pk->second;
  std::vector<std::pair<double, double>> line = s.recordingLine(c.id);  // (recording, song), seconds
  if (line.size() < 2) { const double t = s.tempo.secOf(s.recStart(c)), d = P.frames / P.sr; line = {{0, t}, {d, t + d}}; }
  size_t k = 0;
  auto inFile = [&](double beat) {
    const double t = s.tempo.secOf(beat);
    while (k + 2 < line.size() && line[k + 1].second < t) ++k;
    const auto &p = line[k], &q = line[k + 1];
    return q.second > p.second ? p.first + (t - p.second) / (q.second - p.second) * (q.first - p.first) : p.first;
  };
  const al::dsp::PeakLevels::Level* L = P.levels && !P.levels->levels.empty() ? &P.levels->levels[std::min<size_t>(1, P.levels->levels.size() - 1)] : nullptr;
  const double per = L ? L->frames : P.frames / std::max(1, P.n());
  const long n = L ? L->n() : P.n();
  const float gain = (float)std::pow(10, c.gain / 20);
  double f0 = inFile(a) * P.sr;
  for (size_t i = 0; i < o.size() && per > 0 && n > 0; ++i) {
    const double f1 = inFile(a + (double)(i + 1) * kStep) * P.sr;
    if (f1 > 0 && f0 < P.frames)
      for (long j = std::clamp((long)(std::min(f0, f1) / per), 0L, n - 1), e = std::clamp((long)(std::max(f0, f1) / per), 0L, n - 1); j <= e; ++j)
        o[i] = std::max(o[i], gain * (L ? (float)L->loud[(size_t)j] : (float)std::max(std::abs((int)P.mm[(size_t)j * 2]), std::abs((int)P.mm[(size_t)j * 2 + 1]))) / 32767);
    f0 = f1;
  }
  return o;
}

bool hears(const Value& fx, const char* feed) {
  for (size_t i = 0; i < fx.size(); ++i)
    if (const Value f = fx.at(i); f.get("type").str() == "ech" && (!feed || f.get("p").get("feed").str() == feed)) return true;
  return false;
}
}  // namespace

std::vector<SoundPart> soundParts(const Song& s, const Clip& c) {
  std::vector<SoundPart> o;
  if (c.midi || c.len <= 0) return o;
  const std::vector<float> v = loudness(s, c, c.start, c.start + c.len);
  float top = 0;
  for (float x : v) top = std::max(top, x);
  const float on = std::max(top * .08f, .004f);
  const int gap = (int)std::lround(.2 / kStep), n = (int)v.size();
  for (int i = 0; i < n;) {
    if (v[(size_t)i] < on) { ++i; continue; }
    int e = i + 1;
    for (int q = e; q < n && q - e < gap; ++q) if (v[(size_t)q] >= on) e = q + 1;
    if (e - i >= 2) {
      const double a = c.start + i * kStep, z = std::min(c.start + c.len, c.start + e * kStep);
      for (double b = a; b < z - 1e-6;) {  // cut on the beats
        double to = std::floor(b + 1e-6) + 1;
        if (z - to < .5) to = z; else if (to - b < .25) to += 1;
        to = std::min(to, z);
        o.push_back({b - c.start + c.off, to - b, false});
        b = to;
      }
    }
    i = e;
  }
  for (size_t i = 0; i < o.size(); ++i) o[i].last = i + 1 == o.size() || o[i + 1].at - o[i].at - o[i].len >= Builder::kPhraseGap - 1e-6;
  return o;
}

Value withPhraseEnds(const Song& s, const Value& song) {
  const Value T = song.get("tracks");
  std::set<std::string> in;
  for (size_t i = 0; i < T.size(); ++i)
    if (hears(T.at(i).get("fx"), "ends")) for (const Value& t : Builder::echoTracks(T, idOf(T.at(i)))) in.insert(idOf(t));
  if (in.empty() && gEchoHeld.empty()) return song;
  std::vector<Value> out;
  for (size_t i = 0; i < T.size(); ++i) {
    Value t = T.at(i);
    if (in.count(idOf(t))) {
      const Value C = t.get("clips");
      std::vector<Value> cl;
      bool any = false;
      for (size_t k = 0; k < C.size(); ++k) {
        Value c = C.at(k);
        int ti, ci;
        if (!c.get("notes").isArr() && s.findClip(idOf(c), ti, ci)) {
          std::vector<Value> ends;
          for (const SoundPart& p : soundParts(s, s.tracks[(size_t)ti].clips[(size_t)ci]))
            if (p.last) ends.push_back(fm::makeArr({Value::num(p.at), Value::num(p.len)}));
          c = fm::objWith(c, fm::key("the"), fm::makeArr(std::move(ends)));
          any = true;
        }
        cl.push_back(std::move(c));
      }
      if (any) t = fm::objWith(t, fm::key("clips"), fm::makeArr(std::move(cl)));
    }
    if (const Value fx = t.get("fx"); !gEchoHeld.empty() && hears(fx, nullptr)) {
      std::vector<Value> xs;
      for (size_t k = 0; k < fx.size(); ++k) xs.push_back(idOf(fx.at(k)) == gEchoHeld ? fm::objWith(fx.at(k), fm::key("p"), fm::objWith(fx.at(k).get("p"), fm::key("hold"), Value::num(1))) : fx.at(k));
      t = fm::objWith(t, fm::key("fx"), fm::makeArr(std::move(xs)));
    }
    out.push_back(std::move(t));
  }
  return fm::objWith(song, fm::key("tracks"), fm::makeArr(std::move(out)));
}

double echoStart(const Song& s, const std::string& track, double beat) {
  const double len = dev::EchoSong::kLen, at = std::floor(std::max(0.0, beat) / len + 1e-9) * len;
  double first = -1;
  for (const Value& t : Builder::echoTracks(s.value().get("tracks"), track)) {
    const int i = s.trackIndex(idOf(t));
    if (i < 0) continue;
    for (const Clip& c : s.tracks[(size_t)i].clips) {
      if (c.start < at + len && c.start + c.len > at) return at;
      if (c.start >= at && (first < at || c.start < first)) first = c.start;
      else if (first < 0) first = c.start;
    }
  }
  return first < 0 ? at : std::floor(first / len + 1e-9) * len;  // nothing there: the next clip, or the first one
}

dev::EchoSong echoView(const Song& s, const std::string& track, double from) {
  using E = dev::EchoSong;
  E o;
  o.from = from;
  const double a = from - E::kBack, z = from + E::kLen;
  o.wave.assign((size_t)((E::kBack + E::kLen) * E::kBins), 0.f);
  const std::vector<Value> T = Builder::echoTracks(s.value().get("tracks"), track);
  const std::vector<Builder::EchoNote> N = Builder::echoNotes(T);

  const Builder B(s.value());
  const Value L = B.echoChords(track), lane = s.value().get("chords");
  std::map<double, std::string> names;
  for (size_t i = 0; i < lane.size(); ++i) {
    const Value c = lane.at(i);
    if (c.get("b").isNum()) names[c.get("b").num()] = pr::chordName(c.get("r").isNum() ? (int)c.get("r").num() : 0, std::string(c.get("q").str()));
  }
  std::vector<E::Chord> all;
  for (size_t i = 0; i + 1 < L.size(); i += 2)
    if (const int m = (int)L.at(i + 1).num()) { auto it = names.find(L.at(i).num()); all.push_back({L.at(i).num(), m, it == names.end() ? "" : it->second}); }
  for (size_t i = 0; i < all.size(); ++i) if ((i + 1 >= all.size() || all[i + 1].b > a) && all[i].b < z + E::kLen) o.chords.push_back(all[i]);

  auto put = [&](double b, float v) { const long i = (long)std::floor((b - a) * E::kBins + 1e-6); if (i >= 0 && i < (long)o.wave.size()) o.wave[(size_t)i] = std::max(o.wave[(size_t)i], v); };
  for (const auto& n : N) {
    if (n.note == (size_t)-1 || n.e < a || n.b >= z) continue;
    const Value c = T[n.track].get("clips").at(n.clip), v = c.get("notes").at(n.note).get("v");
    E::Chip q{n.b, n.e, 0, n.own, n.last, false, false, idOf(c) + "|" + std::to_string(n.note)};
    while (q.pc < 11 && !(n.pc >> q.pc & 1)) ++q.pc;
    for (const E::Chord& x : all) if (x.b > n.b + 1e-6) { q.off = !(x.notes & n.pc); break; }
    o.chips.push_back(q);
    const double vel = v.isNum() ? (v.num() > 1 ? v.num() / 127 : v.num()) : .8, len = std::max(.05, n.e - n.b);
    for (double b = n.b; b < n.e + .16; b += .5 / E::kBins)  // no sound to look at: a hit that falls while the note is held
      put(b, (float)((.45 + .55 * vel) * (b < n.e ? 1 - .45 * std::min(1.0, (b - n.b) / std::max(1.0, len)) - .2 * std::min(1.0, (b - n.b) / .2) : .4 * (1 - (b - n.e) / .16))));
  }
  float top = 0;
  std::vector<float> rec(o.wave.size(), 0.f);
  for (const Value& t : T) {
    const int i = s.trackIndex(idOf(t));
    if (i < 0) continue;
    for (const Clip& c : s.tracks[(size_t)i].clips) {
      if (c.midi || c.mute || c.start >= z || c.start + c.len <= a) continue;
      const double ca = std::max(a, c.start), cz = std::min(z, c.start + c.len);
      const std::vector<float> v = loudness(s, c, ca, cz);
      for (size_t k = 0; k < v.size(); ++k) { const long j = (long)std::floor((ca + (double)k * kStep - a) * E::kBins + 1e-6); if (j >= 0 && j < (long)rec.size()) rec[(size_t)j] = std::max(rec[(size_t)j], v[k]); }
      const Value th = s.clipValue(c.id).get("th");
      for (const SoundPart& p : soundParts(s, c)) {
        const double b = c.start + p.at - c.off, e = b + p.len;
        if (e < a || b >= z) continue;
        E::Chip q{b, e, 0, false, p.last, false, true, c.id + "|" + std::to_string(p.at) + "|" + std::to_string(p.len)};
        for (size_t k = 0; k < th.size(); ++k) { const double s0 = th.at(k).at(0).num(), l0 = th.at(k).at(1).num(); q.own = q.own || (s0 < p.at + p.len - .02 && s0 + l0 > p.at + .02); }
        o.chips.push_back(q);
      }
    }
  }
  for (float x : rec) top = std::max(top, x);
  if (top > .004f) for (size_t i = 0; i < rec.size(); ++i) o.wave[i] = std::max(o.wave[i], rec[i] / top);
  std::stable_sort(o.chips.begin(), o.chips.end(), [](const E::Chip& x, const E::Chip& y) { return x.b < y.b; });
  return o;
}

bool echoThrow(Song& s, const std::string& track, const std::string& device, const std::string& what) {
  const Value T = s.value().get("tracks");
  const std::vector<Value> from = Builder::echoTracks(T, track);
  const std::vector<Builder::EchoNote> N = Builder::echoNotes(from);
  std::string feed = "all";
  Value fx;
  const int me = s.trackIndex(track);
  if (me >= 0) fx = T.at((size_t)me).get("fx"); else fx = s.value().get("mfx");
  for (size_t i = 0; i < fx.size(); ++i) if (idOf(fx.at(i)) == device) if (const auto f = fx.at(i).get("p").get("feed").str(); !f.empty()) feed = std::string(f);
  double a = 0, z = -1;
  const bool none = what == "none", span = what.rfind("span|", 0) == 0;
  if (span) { char* q = nullptr; a = std::strtod(what.c_str() + 5, &q); if (!q || *q != '|') return false; z = std::strtod(q + 1, nullptr); }

  std::map<std::string, std::set<size_t>> notes;                       // clip -> the notes that echo
  std::map<std::string, std::vector<std::pair<double, double>>> cuts;  // clip -> the parts that echo
  std::set<std::string> clips;
  bool hit = none;
  auto lit = [&](bool own, bool last) { return feed == "all" || (feed == "ends" ? last : own); };
  for (const Value& t : from) {
    const Value C = t.get("clips");
    for (size_t k = 0; k < C.size(); ++k) clips.insert(idOf(C.at(k)));
  }
  for (const auto& n : N) {
    if (n.note == (size_t)-1) continue;
    const std::string id = idOf(from[n.track].get("clips").at(n.clip)), at = id + "|" + std::to_string(n.note);
    bool on = !none && lit(n.own, n.last);
    if (at == what) { on = !on; hit = true; }
    if (span && n.e > a + 1e-6 && n.b < z) { on = true; hit = true; }
    if (on) notes[id].insert(n.note);
  }
  for (const std::string& id : clips) {
    int ti, ci;
    if (!s.findClip(id, ti, ci) || s.tracks[(size_t)ti].clips[(size_t)ci].midi) continue;
    const Clip& c = s.tracks[(size_t)ti].clips[(size_t)ci];
    const Value th = s.clipValue(id).get("th");
    for (const SoundPart& p : soundParts(s, c)) {
      bool own = false;
      for (size_t k = 0; k < th.size(); ++k) own = own || (th.at(k).at(0).num() < p.at + p.len - .02 && th.at(k).at(0).num() + th.at(k).at(1).num() > p.at + .02);
      bool on = !none && lit(own, p.last);
      if (id + "|" + std::to_string(p.at) + "|" + std::to_string(p.len) == what) { on = !on; hit = true; }
      const double b = c.start + p.at - c.off;
      if (span && b + p.len > a + 1e-6 && b < z) { on = true; hit = true; }
      if (on) cuts[id].push_back({p.at, p.len});
    }
  }
  if (!hit) return false;

  std::set<std::string> ours;
  for (const Value& t : from) ours.insert(idOf(t));
  ours.insert(track);
  std::vector<int> ts;
  for (int i = 0; i < (int)s.tracks.size(); ++i) if (ours.count(s.tracks[(size_t)i].id)) ts.push_back(i);
  auto own = [&](const Value& list) {
    std::vector<Value> xs;
    for (size_t i = 0; i < list.size(); ++i) {
      Value f = list.at(i);
      if (idOf(f) == device) f = fm::objWith(f, fm::key("p"), fm::objWith(f.get("p").isObj() ? f.get("p") : fm::emptyObj(), fm::key("feed"), Value::str("own")));
      xs.push_back(std::move(f));
    }
    return fm::makeArr(std::move(xs));
  };
  return s.editTracks(ts, "Notes that echo", [&](Value& t) {
    if (idOf(t) == track) t = fm::objWith(t, fm::key("fx"), own(t.get("fx")));
    const Value C = t.get("clips");
    std::vector<Value> cl;
    for (size_t k = 0; k < C.size(); ++k) {
      Value c = C.at(k);
      const std::string id = idOf(c);
      if (const Value ns = c.get("notes"); ns.isArr()) {
        std::vector<Value> out;
        bool any = false;
        for (size_t i = 0; i < ns.size(); ++i) {
          Value n = ns.at(i);
          const bool was = fm::scene::truthy(n.get("th")), is = notes.count(id) && notes[id].count(i);
          if (was != is) { n = is ? fm::objWith(n, fm::key("th"), Value::num(1)) : fm::objWithout(n, fm::key("th")); any = true; }
          out.push_back(std::move(n));
        }
        if (any) c = fm::objWith(c, fm::key("notes"), fm::makeArr(std::move(out)));
      } else {
        std::vector<Value> out;
        for (auto& [b, l] : cuts[id]) out.push_back(fm::makeArr({Value::num(b), Value::num(l)}));
        if (out.empty()) { if (!c.get("th").isNull()) c = fm::objWithout(c, fm::key("th")); }
        else c = fm::objWith(c, fm::key("th"), fm::makeArr(std::move(out)));
      }
      cl.push_back(std::move(c));
    }
    if (C.isArr()) t = fm::objWith(t, fm::key("clips"), fm::makeArr(std::move(cl)));
  });
}

}  // namespace fn::song
