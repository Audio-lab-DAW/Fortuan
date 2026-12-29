#include "singer/lines.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../singing/words.h"
#include "ai/net.h"

namespace fn::singer {

namespace {
constexpr double kLead = .3, kTail = .3;  // seconds of rest around a line: room for the first consonants and the last breath
constexpr double kMost = 18;              // seconds: a longer line is sung in parts (the network's memory and patience)
double num(const fm::Value& v, double d = 0) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }
bool on(const fm::Value& v) { return v.isBool() ? v.boolean() : num(v) != 0; }

struct Note {
  double a = 0, b = 0, beat = 0, loud = .8;  // seconds of the song, its beat
  int pitch = 60, line = 0, take = 0, word = 0;  // word: which of `words`
  bool first = false;
};
}  // namespace

double Line::seconds() const {
  double s = 0;
  for (const Syl& n : notes) s += n.sec;
  return s;
}

std::string Line::key(const std::string& network) const {
  std::string t = network + "|" + who + "|" + std::to_string(seed);
  char b[64];
  for (const Syl& n : notes) {
    std::snprintf(b, sizeof b, "|%ld,%d,%d,", std::lround(n.sec * 1000), n.pitch, n.type);  // to a millisecond
    t += b + n.word;
  }
  return ai::sha256(t.data(), t.size()).substr(0, 32);
}

std::vector<Line> linesOf(const fm::Value& inst, const song::TempoMap& tempo) {
  std::vector<Line> out;
  const fm::Value vs = inst.get("vs"), vox = inst.get("vox"), crew = vox.get("crew");
  if (!vs.isArr() || !vs.size()) return out;
  for (size_t i = 0; i < crew.size(); ++i)
    if (crew.at(i).get("k").str() == "lead" && on(crew.at(i).get("off"))) return out;  // the lead is silent
  std::string who(vox.get("who").str());
  if (who.empty()) who = num(inst.get("size"), 16) < 15.6 ? "mira" : "teo";  // nobody chosen: as long a throat as the knob says
  const int shift = (int)std::lround(num(inst.get("tune")));

  // the melody: the highest note of each moment, with the syllable that is written on any note of it
  std::vector<fm::Value> E;
  for (size_t i = 0; i < vs.size(); ++i) if (vs.at(i).size() >= 8) E.push_back(vs.at(i));
  std::stable_sort(E.begin(), E.end(), [](const fm::Value& a, const fm::Value& b) { return num(a.at(0)) < num(b.at(0)) - 1e-9; });
  std::vector<Note> N;
  std::vector<std::string> words;
  int li = -1, wi = -1;
  for (size_t i = 0; i < E.size();) {
    size_t j = i, top = i, said = E.size();
    const double b0 = num(E[i].at(0));
    for (; j < E.size() && num(E[j].at(0)) < b0 + .02; ++j) {
      if (num(E[j].at(2)) > num(E[top].at(2))) top = j;
      if (said == E.size() && !E[j].at(7).str().empty()) said = j;
    }
    const fm::Value &m = E[top], &w = said < E.size() ? E[said] : m;
    const std::string ph(w.at(7).str());
    Note n;
    n.beat = b0;
    n.a = tempo.secOf(b0);
    n.b = tempo.secOf(b0 + std::max(1e-3, num(m.at(1), .25)));
    n.pitch = std::clamp((int)std::lround(num(m.at(2), 60)) + shift, 24, 96);
    n.loud = .42 + .55 * num(m.at(3), .8);
    n.take = (int)num(m.at(11));
    i = j;
    if (ph.empty()) {  // the vowel before goes on
      if (words.empty()) continue;
      n.line = li;
      n.word = (int)words.size() - 1;
    } else {
      const int l = (int)num(w.at(4)), k = (int)num(w.at(5));
      const std::string s = [&] { std::string r; for (const std::string& x : al::vox::splitSounds(ph)) r += (r.empty() ? "" : "-") + x; return r; }();
      if (l != li || k != wi || words.empty()) { words.push_back(s); n.first = true; }
      else words.back() += "-" + s;  // a further syllable of the word
      li = l, wi = k;
      n.line = l;
      n.word = (int)words.size() - 1;
    }
    if (!N.empty()) N.back().b = std::max(N.back().a + .01, std::min(N.back().b, n.a));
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

  const double bps = tempo.first() / 60;  // the engine counts beats at the first tempo
  for (size_t p = 0; p < parts.size(); ++p) {
    const auto [a, b] = parts[p];
    Line L;
    L.who = who;
    L.seed = 1 + (uint32_t)N[a].take * 7919u;
    L.beat = N[a].beat;
    L.end = tempo.beatOf(N[b - 1].b);
    L.at = tempo.line(N[a].beat) - kLead * bps;
    // where two lines are close, they meet in the middle of the rest between them; a word's first consonants belong to it
    const double before = p ? N[a].a - N[parts[p - 1].second - 1].b : 9, after = p + 1 < parts.size() ? N[parts[p + 1].first].a - N[b - 1].b : 9;
    L.from = tempo.line(N[a].beat) - std::min(kLead, std::max(.05, before * .7)) * bps;
    L.notes.push_back({kLead, "", 0, 1});
    double t = kLead;
    for (size_t i = a; i < b; ++i) {
      if (i > a) {
        const double rest = N[i].a - N[i - 1].b;
        if (rest >= .06) { L.notes.push_back({rest, "", 0, 1}); t += rest; }
        else if (rest > 0) { L.notes.back().sec += rest; t += rest; }  // too short for a rest: the note lasts
      }
      L.loud.push_back({(float)t, (float)N[i].loud});
      L.notes.push_back({N[i].b - N[i].a, words[(size_t)N[i].word], N[i].pitch, N[i].first ? 2 : 3});
      t += N[i].b - N[i].a;
    }
    L.to = L.at + (t + std::min(kTail, std::max(0., after * .3))) * bps;
    L.notes.push_back({kTail, "", 0, 1});
    out.push_back(std::move(L));
  }
  return out;
}

}  // namespace fn::singer
