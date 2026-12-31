// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "singer/lines.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../instruments/vox.h"
#include "../singing/words.h"
#include "ai/net.h"

namespace fn::singer {

namespace {
constexpr double kLead = .3, kTail = .5;  // seconds of rest around a line: room for the first consonants, and for the voice to die away
constexpr double kBreath = .3;            // seconds a singer needs between two lines: the last note gives them
constexpr double kMost = 18;              // seconds: a longer line is sung in parts (the network's memory and patience)
double num(const fm::Value& v, double d = 0) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }

struct Note {
  double a = 0, b = 0, beat = 0, loud = .8;  // seconds of the song, its beat
  int pitch = 60, line = 0, word = 0;        // word: which of `words`
  uint32_t seed = 1;
  size_t from = 0;                           // which of the part's notes
  bool first = false, says = false;          // it begins a word; it says a syllable, and does not hold the one before
};
// the few settings the choir reads, as the engine holds them
al::JValue jOf(const fm::Value& v) {
  al::JValue o;
  if (v.isBool()) { o.t = al::JValue::Bool; o.b = v.boolean(); }
  else if (v.isNum() && std::isfinite(v.num())) { o.t = al::JValue::Number; o.n = v.num(); }
  else if (v.isStr()) { o.t = al::JValue::String; o.s = std::string(v.str()); }
  else if (v.isArr()) { o.t = al::JValue::Array; for (size_t i = 0; i < v.size(); ++i) o.a.push_back(jOf(v.at(i))); }
  else if (v.isObj()) { o.t = al::JValue::Object; for (uint32_t i = 0; i < v.obj()->size(); ++i) o.o.emplace_back(fm::keyText(v.obj()->keyAt(i)), jOf(v.obj()->valAt(i))); }
  else o.t = al::JValue::Null;
  return o;
}
}  // namespace

double Line::seconds() const {
  double s = 0;
  for (const Syl& n : notes) s += n.sec;
  return s;
}

std::string Line::key(const std::string& network, bool free) const {
  std::string t = network + "|" + who + "|" + std::to_string(seed);
  char b[64];
  for (const Syl& n : notes) {
    std::snprintf(b, sizeof b, "|%ld,%d,%d,", std::lround(n.sec * 1000), n.pitch, n.type);  // to a millisecond
    t += b + n.word;
  }
  if (!free) for (const Shape& s : shapes) t += "|" + std::to_string(std::lround(s.from * 1000)) + s.text();
  return ai::sha256(t.data(), t.size()).substr(0, 32);
}

namespace {
void partLines(const al::inst::sung::Part& P, int part, const std::string& who, int shift, const song::TempoMap& tempo, std::vector<Line>& out) {
  const bool lead = P.role == al::inst::sung::LEAD;
  std::vector<Note> N;
  std::vector<std::string> words;
  int li = -1, wi = -1;
  uint32_t at = 0;
  for (size_t i = 0; i < P.n.size(); ++i) {
    const auto& m = P.n[i];
    Note n;
    n.beat = m.b;
    n.from = i;
    // nobody doubles a voice to the millisecond, and a further take is not the first one again. Counted from the line's first note, so
    // that a line keeps its take whatever is written before it
    const bool on = !P.said[i].empty() && m.line != li;
    at = on || !i ? 0 : at + 1;
    n.seed = P.seed * 7919u + (uint32_t)m.take * 104729u;
    const double late = (lead ? 0 : .02 * al::inst::sung::roll(n.seed, at)) + (m.take > 0 ? .016 * al::inst::sung::roll(n.seed + 1, at) : 0);
    n.a = std::max(0., tempo.secOf(m.b) + late);
    n.b = std::max(n.a + .02, tempo.secOf(m.e));
    n.pitch = std::clamp((int)std::lround(m.m) + shift, 24, 96);
    n.loud = m.loud;
    const std::string& ph = P.said[i];
    if (ph.empty()) {  // the vowel before goes on
      if (words.empty()) continue;
      n.line = li;
      n.word = (int)words.size() - 1;
    } else {
      std::string s;
      for (const std::string& x : al::vox::splitSounds(ph)) s += (s.empty() ? "" : "-") + x;
      // each syllable goes to the network as a word of its own: given whole, "until" is sung on its first note and only held on the second
      n.first = m.line != li || m.wi != wi || words.empty();
      n.says = true;
      words.push_back(s);
      li = m.line, wi = m.wi;
      n.line = li;
      n.word = (int)words.size() - 1;
    }
    if (!N.empty()) { n.a = std::max(n.a, N.back().a + .02); n.b = std::max(n.b, n.a + .02); N.back().b = std::max(N.back().a + .01, std::min(N.back().b, n.a)); }
    N.push_back(n);
  }

  // lines; one that is too long is cut at its longest rest, and only between words
  std::vector<std::pair<size_t, size_t>> parts;
  auto cut = [&](auto& self, size_t a, size_t b) -> void {
    if (N[b - 1].b - N[a].a > kMost) {
      size_t best = 0;
      double most = -1;
      for (size_t i = a + 1; i < b; ++i)
        if (N[i].first && N[i].a - N[a].a > 2 && N[b - 1].b - N[i].a > 2) {
          const double mid = 1 - std::fabs((N[i].a - N[a].a) / (N[b - 1].b - N[a].a) - .5), gap = N[i].a - N[i - 1].b + .2 * mid;
          if (gap > most) { most = gap; best = i; }
        }
      if (best) { self(self, a, best); self(self, best, b); return; }
    }
    parts.push_back({a, b});
  };
  for (size_t a = 0; a < N.size();) {
    size_t b = a + 1;
    while (b < N.size() && N[b].line == N[a].line && N[b].a - N[b - 1].b < 4) ++b;
    cut(cut, a, b);
    a = b;
  }
  // a breath before the next line: two lines never run into each other
  for (size_t p = 0; p + 1 < parts.size(); ++p) {
    Note& last = N[parts[p].second - 1];
    last.b = std::max(last.a + .55 * (last.b - last.a), std::min(last.b, N[parts[p + 1].first].a - kBreath));
  }

  const double bps = tempo.first() / 60;  // the engine counts beats at the first tempo
  for (const auto& [a, b] : parts) {
    Line L;
    L.who = who;
    L.part = part;
    L.lead = lead;
    L.seed = 1 + N[a].seed % 1000003u;
    if (const al::vox::Person* p = al::vox::personOf(who)) L.swing = {p->vib, p->rate};
    L.beat = N[a].beat;
    L.end = tempo.beatOf(N[b - 1].b);
    const double before = std::min(kLead, N[a].a);  // a line at the very start of the song has no time before it: its first consonant is sung on the beat
    L.at = (N[a].a - before) * bps;
    L.from = N[a].a * bps;
    double t = 0;
    if (before > .02) { L.notes.push_back({before, "", 0, 1}); t = before; }
    for (size_t i = a; i < b; ++i) {
      if (i > a) {
        const double rest = N[i].a - N[i - 1].b;
        if (rest >= .06) { L.notes.push_back({rest, "", 0, 1}); t += rest; }
        else if (rest > 0) {  // too short for a rest: the note lasts
          if (!L.shapes.empty() && L.shapes.back().to > t - 1e-9) L.shapes.back().to += rest;
          L.notes.back().sec += rest;
          t += rest;
        }
      }
      L.loud.push_back({(float)t, (float)N[i].loud});
      L.notes.push_back({N[i].b - N[i].a, words[(size_t)N[i].word], N[i].pitch, N[i].says ? 2 : 3});
      const auto& m = P.n[N[i].from];
      Shape s;
      s.from = t, s.to = t + N[i].b - N[i].a, s.pitch = N[i].pitch, s.slide = m.askSc, s.vibrato = m.askVb;
      for (int k = 0; k < m.nps; ++k) {
        const auto& q = P.pts[(size_t)(m.ps + k)];
        if (q.eased && k)  // a soft part, as short straight ones
          for (int j = 1; j < 5; ++j) {
            const float f = (float)j / 5, x = P.pts[(size_t)(m.ps + k - 1)].t;
            s.drawn.push_back({x + (q.t - x) * f, P.slide(m, x + (q.t - x) * f)});
          }
        s.drawn.push_back({q.t, q.st});
      }
      if (s.changes()) L.shapes.push_back(std::move(s));
      t += N[i].b - N[i].a;
    }
    L.to = L.at + t * bps;
    L.notes.push_back({kTail, "", 0, 1});
    out.push_back(std::move(L));
  }
}
}  // namespace

std::vector<Line> linesOf(const fm::Value& inst, const song::TempoMap& tempo) {
  std::vector<Line> out;
  if (!inst.get("vs").isArr() || !inst.get("vs").size()) return out;
  al::JValue o;
  o.t = al::JValue::Object;
  for (const char* k : {"vs", "vr", "vk", "vox"}) o.o.emplace_back(k, jOf(inst.get(k)));
  al::inst::sung::Choir C;
  C.read(o, (int)std::lround(num(inst.get("sing"), 1)));
  std::string own(inst.get("vox").get("who").str());
  if (!al::vox::personOf(own)) own = num(inst.get("size"), 16) < 15.6 ? "mira" : "teo";  // nobody chosen: as long a throat as the knob says
  const int shift = (int)std::lround(num(inst.get("tune")));
  for (size_t i = 0; i < C.parts.size(); ++i) partLines(C.parts[i], (int)i, C.parts[i].own ? C.parts[i].who.id : own, shift, tempo, out);
  std::stable_sort(out.begin(), out.end(), [](const Line& a, const Line& b) { return a.at < b.at; });
  return out;
}

}  // namespace fn::singer
