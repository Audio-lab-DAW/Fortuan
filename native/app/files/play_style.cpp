// Fortuan Native (task PS1): see play_style.h.
#include "files/play_style.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace fn::files::style {

namespace {
constexpr int kMinHeard = 8;          // notes a reading needs
constexpr double kTogether = 0.12;    // beats: notes this close are struck together (as in song/voice_split)
constexpr double kShort = 0.3;        // beats: a note this short and not fast is a stab
constexpr double kFastLo = 0.125, kFastHi = 0.5;   // the "fast" limit stays between a 32nd and an 8th of a beat
constexpr double kLongLo = 1.5, kLongHi = 4.0;     // the "pad" limit stays between a dotted quarter and a whole bar
constexpr int kLookBack = 4;          // earlier notes a repeat is looked for in
constexpr double kRepeatSpan = 2.0;   // of the fast limit: the same key within this many fast gaps is a repeat

// the value at quantile q (0..1) of v; v is changed (sorted)
double percentile(std::vector<double>& v, double q) {
  std::sort(v.begin(), v.end());
  const size_t i = (size_t)std::floor(q * (double)(v.size() - 1));
  return v[std::min(i, v.size() - 1)];
}

std::vector<Hit> sorted(const std::vector<Hit>& hits) {
  std::vector<Hit> o = hits;
  std::stable_sort(o.begin(), o.end(), [](const Hit& a, const Hit& b) { return a.s < b.s; });
  return o;
}
}  // namespace

const char* name(Style s) {
  switch (s) {
    case Style::Run: return "Run";
    case Style::Repeat: return "Repeat";
    case Style::Chord: return "Chord";
    case Style::Pad: return "Pad";
    case Style::Stab: return "Stab";
    case Style::Line: return "Line";
  }
  return "Line";
}

Profile read(const std::vector<Hit>& hits) {
  Profile p;
  p.heard = (int)hits.size();
  if ((int)hits.size() < kMinHeard) return p;
  const std::vector<Hit> h = sorted(hits);
  std::vector<double> gaps, lens;
  for (size_t i = 0; i < h.size(); ++i) {
    lens.push_back(std::max(0.0, h[i].e - h[i].s));
    if (i && h[i].s - h[i - 1].s > 1e-6) gaps.push_back(h[i].s - h[i - 1].s);
  }
  if (gaps.size() >= 4) p.fast = std::clamp(percentile(gaps, 0.35), kFastLo, kFastHi);
  p.longNote = std::clamp(percentile(lens, 0.8), kLongLo, kLongHi);
  return p;
}

void Learner::add(const std::vector<Hit>& hits, double weight) {
  if ((int)hits.size() < kMinHeard) return;
  const Profile now = read(hits);
  const double w = std::clamp(weight, 0.0, 1.0);
  if (fP.heard == 0) fP = now;  // the first take sets the limits
  else {
    fP.fast = fP.fast * (1 - w) + now.fast * w;
    fP.longNote = fP.longNote * (1 - w) + now.longNote * w;
  }
  fP.heard += now.heard;
}

std::vector<Style> classify(const std::vector<Hit>& hits, const Profile& p) {
  // work in the order of the notes' starts, then hand the styles back in the order given
  std::vector<int> order(hits.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return hits[(size_t)a].s < hits[(size_t)b].s; });

  std::vector<Style> out(hits.size(), Style::Line);
  for (size_t k = 0; k < order.size(); ++k) {
    const Hit& n = hits[(size_t)order[k]];
    const double len = std::max(0.0, n.e - n.s);
    const double inf = 1e30;

    // gaps to the notes next to it in the order of starts
    const double prevGap = k ? n.s - hits[(size_t)order[k - 1]].s : inf;
    const double nextGap = k + 1 < order.size() ? hits[(size_t)order[k + 1]].s - n.s : inf;
    const double gap = std::min(prevGap, nextGap);

    // struck together with another key
    bool chord = false;
    for (size_t j = k + 1; j < order.size() && hits[(size_t)order[j]].s - n.s <= kTogether; ++j) chord = true;
    for (size_t j = k; j-- > 0 && n.s - hits[(size_t)order[j]].s <= kTogether;) chord = true;

    // the same key again, quickly, among the few notes before it
    bool repeat = false;
    for (size_t j = k; j-- > 0 && (int)(k - j) <= kLookBack;) {
      const Hit& o = hits[(size_t)order[j]];
      if (o.p == n.p && n.s - o.s <= kRepeatSpan * p.fast + 1e-9) { repeat = true; break; }
    }

    Style st;
    if (len >= p.longNote) st = Style::Pad;               // held: rings on under the next notes
    else if (chord) st = Style::Chord;                    // struck with another key, not held
    else if (repeat) st = Style::Repeat;                  // the same key again, fast
    else if (gap <= p.fast + 1e-9) st = Style::Run;       // one note after another, fast
    else if (len <= kShort) st = Style::Stab;             // short and separate, not fast
    else st = Style::Line;                                // slow and single
    out[(size_t)order[k]] = st;
  }
  return out;
}

}  // namespace fn::files::style
