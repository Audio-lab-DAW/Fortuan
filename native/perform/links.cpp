// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: which pad is which sound (see links.h).
#include "perform/links.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace fn::perform {
namespace {

constexpr double kTogether = 1. / 32;  // beats: notes this close are one chord

struct Event { double at = 0; std::vector<int> slices; };  // indices into Section::slices
struct Voice {
  int stem = 0, kind = -1, note = -1;
  bool whole = false;  // everything of its stem
  std::vector<Event> ev;
};

double wrap(double x, double n) { x = std::fmod(x, n); return x < 0 ? x + n : x; }

// how far x is from the nearest of o (rising, 0..len), round the loop; which one
double nearest(const std::vector<double>& o, double x, double len, size_t* which = nullptr) {
  if (o.empty()) return 1e9;
  x = wrap(x, len);
  const size_t i = (size_t)(std::lower_bound(o.begin(), o.end(), x) - o.begin()), n = o.size();
  const size_t a = (i + n - 1) % n, b = i % n;
  const double da = x - o[a] - (i == 0 ? -len : 0), db = x - o[b] - (i == n ? len : 0);
  if (which) *which = std::fabs(da) < std::fabs(db) ? a : b;
  return std::fabs(da) < std::fabs(db) ? da : db;
}

std::vector<Voice> voicesOf(const Section& s) {
  std::vector<int> order;
  for (int i = 0; i < (int)s.slices.size(); ++i) if (s.slices[(size_t)i].at >= 0 && s.slices[(size_t)i].at < s.len) order.push_back(i);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return s.slices[(size_t)a].at < s.slices[(size_t)b].at; });
  std::map<std::pair<int, int>, std::vector<Event>> byKind;  // stem, kind
  std::map<int, std::vector<Event>> byStem;
  auto add = [&](std::vector<Event>& v, int i) {
    if (v.empty() || s.slices[(size_t)i].at - v.back().at > kTogether) v.push_back({s.slices[(size_t)i].at, {}});
    v.back().slices.push_back(i);
  };
  for (int i : order) add(byKind[{s.slices[(size_t)i].stem, s.slices[(size_t)i].kind}], i), add(byStem[s.slices[(size_t)i].stem], i);
  std::vector<Voice> out;
  std::map<int, int> parts;
  for (auto& [k, evs] : byKind) {
    std::map<std::vector<int>, Voice> byNotes;  // the same note or chord
    for (auto& e : evs) {
      std::vector<int> notes;
      for (int i : e.slices) notes.push_back(s.slices[(size_t)i].note);
      std::sort(notes.begin(), notes.end());
      Voice& v = byNotes[notes];
      v.stem = k.first; v.kind = k.second; v.note = notes.size() == 1 ? notes[0] : -1;
      v.ev.push_back(e);
    }
    for (auto& [n, v] : byNotes) { ++parts[v.stem]; out.push_back(std::move(v)); }
  }
  for (auto& [stem, evs] : byStem) if (parts[stem] > 1) out.push_back({stem, -1, -1, true, evs});
  return out;
}

// the best pairs (rows to columns, each column once), Hungarian method; -1: no column left. m: worth, 0 or more
std::vector<int> pairs(const std::vector<std::vector<double>>& m) {
  const int rows = (int)m.size(), cols = rows ? (int)m[0].size() : 0, n = std::max(rows, cols);
  std::vector<double> u((size_t)n + 1), v((size_t)n + 1);
  std::vector<int> p((size_t)n + 1), way((size_t)n + 1);
  auto cost = [&](int r, int c) { return r < rows && c < cols ? -m[(size_t)r][(size_t)c] : 0.; };
  for (int i = 1; i <= n; ++i) {
    p[0] = i;
    int j0 = 0;
    std::vector<double> least((size_t)n + 1, std::numeric_limits<double>::infinity());
    std::vector<char> used((size_t)n + 1);
    do {
      used[(size_t)j0] = 1;
      const int i0 = p[(size_t)j0];
      double d = std::numeric_limits<double>::infinity();
      int j1 = 0;
      for (int j = 1; j <= n; ++j) {
        if (used[(size_t)j]) continue;
        const double c = cost(i0 - 1, j - 1) - u[(size_t)i0] - v[(size_t)j];
        if (c < least[(size_t)j]) least[(size_t)j] = c, way[(size_t)j] = j0;
        if (least[(size_t)j] < d) d = least[(size_t)j], j1 = j;
      }
      for (int j = 0; j <= n; ++j) {
        if (used[(size_t)j]) u[(size_t)p[(size_t)j]] += d, v[(size_t)j] -= d;
        else least[(size_t)j] -= d;
      }
      j0 = j1;
    } while (p[(size_t)j0]);
    do { const int j1 = way[(size_t)j0]; p[(size_t)j0] = p[(size_t)j1]; j0 = j1; } while (j0);
  }
  std::vector<int> out((size_t)rows, -1);
  for (int j = 1; j <= cols; ++j) if (p[(size_t)j] >= 1 && p[(size_t)j] <= rows) out[(size_t)p[(size_t)j] - 1] = j - 1;
  return out;
}

}  // namespace

Learned learn(const Section& s, const std::vector<Hit>& hits, int cols, int rows) {
  Learned out;
  const double sec = 60 / s.bpm;  // of a beat
  std::map<int, std::vector<double>> byPad;
  double first = 1e18, last = -1e18;
  for (auto& h : hits) {
    if (h.pad < 0 || h.pad >= cols * rows || !std::isfinite(h.at)) continue;
    byPad[h.pad].push_back(h.at);
    first = std::min(first, h.at); last = std::max(last, h.at);
  }
  std::vector<int> pads;
  for (auto& [p, v] : byPad) { pads.push_back(p); std::sort(v.begin(), v.end()); }
  const auto vs = voicesOf(s);
  if (pads.empty() || vs.empty() || s.len <= 0) { out.shapes = shapesOf(pads, cols, rows); return out; }

  std::vector<double> all;
  std::vector<std::vector<double>> on(vs.size());
  for (size_t j = 0; j < vs.size(); ++j) for (auto& e : vs[j].ev) on[j].push_back(e.at), all.push_back(e.at);
  std::sort(all.begin(), all.end());
  // nobody plays along with what can't be heard: next to nothing against the loudest of its stem
  std::map<int, float> loud;
  for (auto& x : s.slices) loud[x.stem] = std::max(loud[x.stem], x.gain);
  std::vector<std::vector<char>> heard(vs.size());
  for (size_t j = 0; j < vs.size(); ++j)
    for (auto& e : vs[j].ev) heard[j].push_back(std::any_of(e.slices.begin(), e.slices.end(), [&](int i) { return s.slices[(size_t)i].gain > .05f * loud[s.slices[(size_t)i].stem]; }));

  // the player's lateness: where the pads together agree best with the sounds (each pad with the one it fits best). A little
  // lateness is more likely than a lot: at a fast tempo the next sixteenth is only 90 ms away
  auto close = [&](double beats, double width = .032) { const double x = beats * sec / width; return std::exp(-.5 * x * x); };
  double best = -1;
  for (int ms = -90; ms <= 90; ms += 6) {
    double sum = 0;
    for (auto& [p, v] : byPad) {
      double top = 0;
      for (size_t j = 0; j < vs.size(); ++j) {
        if (vs[j].whole) continue;
        double f = 0;
        for (double h : v) f += close(nearest(on[j], h - ms / 1000. / sec, s.len));
        // a sound that comes all the time is near everything: what counts is how much better than chance
        const double chance = std::min(.9, (double)on[j].size() * .08 / (s.len * sec));
        top = std::max(top, f - chance * (double)v.size());
      }
      sum += top;
    }
    sum *= std::exp(-.5 * ms * ms / 6400.);
    if (sum > best) best = sum, out.late = ms / 1000.;
  }
  std::vector<double> d;  // and then finer
  for (auto& [p, v] : byPad) for (double h : v) if (const double x = nearest(all, h - out.late / sec, s.len) * sec; std::fabs(x) < .035) d.push_back(x);
  if (!d.empty()) { std::nth_element(d.begin(), d.begin() + (long)d.size() / 2, d.end()); out.late += d[d.size() / 2]; }
  const double off = out.late / sec;
  first -= off + .25; last -= off - .25;
  const int rounds = std::max(1, (int)std::ceil((last - first) / s.len - .25));

  // both ways
  std::vector<std::vector<double>> agree(pads.size(), std::vector<double>(vs.size())), worth = agree;
  for (size_t i = 0; i < pads.size(); ++i) {
    const auto& h = byPad[pads[i]];
    for (size_t j = 0; j < vs.size(); ++j) {
      double f = 0, g = 0;
      int n = 0;
      for (double x : h) f += close(nearest(on[j], x - off, s.len));
      f /= (double)h.size();
      for (size_t e = 0; e < on[j].size(); ++e) {
        const double o = on[j][e];
        if (!heard[j][e]) continue;
        for (double t = o + s.len * std::ceil((first - o) / s.len); t <= last; t += s.len) {
          const auto k = std::lower_bound(h.begin(), h.end(), t + off);
          double m = 1e9;
          if (k != h.end()) m = *k - t - off;
          if (k != h.begin()) m = std::min(m, t + off - *std::prev(k));
          g += close(m); ++n;
        }
      }
      if (n) g /= n;
      agree[i][j] = f + g > 1e-9 ? 2 * f * g / (f + g) : 0;
      worth[i][j] = agree[i][j] * std::log1p((double)h.size());
    }
  }

  // a shape is most often one instrument: its best stem counts more
  out.shapes = shapesOf(pads, cols, rows);
  auto row = [&](int pad) { return (size_t)(std::lower_bound(pads.begin(), pads.end(), pad) - pads.begin()); };
  auto m = worth;
  for (auto& sh : out.shapes) {
    if (sh.pads.size() < 2) continue;
    std::set<int> stems;
    for (auto& v : vs) stems.insert(v.stem);
    double most = 0;
    int stem = -1;
    for (int t : stems) {
      std::vector<std::vector<double>> part;
      for (int p : sh.pads) {
        part.emplace_back();
        for (size_t j = 0; j < vs.size(); ++j) if (vs[j].stem == t) part.back().push_back(worth[row(p)][j]);
      }
      const auto a = pairs(part);
      double sum = 0;
      for (size_t i = 0; i < a.size(); ++i) if (a[i] >= 0) sum += part[i][(size_t)a[i]];
      if (sum > most) most = sum, stem = t;
    }
    for (int p : sh.pads) for (size_t j = 0; j < vs.size(); ++j) if (vs[j].stem == stem) m[row(p)][j] *= 1.3;
  }
  auto got = pairs(m);
  // a pad for "all the drums" beside pads that already are the drums makes no sense: then it is something else with that rhythm
  for (size_t j = 0; j < vs.size(); ++j) {
    if (!vs[j].whole) continue;
    size_t have = 0;
    for (size_t i = 0; i < pads.size(); ++i) if (got[i] >= 0 && !vs[(size_t)got[i]].whole && vs[(size_t)got[i]].stem == vs[j].stem) have += vs[(size_t)got[i]].ev.size();
    if (have * 2 > vs[j].ev.size()) for (auto& r : m) r[j] = 0;
  }
  got = pairs(m);
  for (size_t i = 0; i < pads.size(); ++i) {  // a second pad may play the same sound (two fingers on the hats)
    const size_t top = (size_t)(std::max_element(m[i].begin(), m[i].end()) - m[i].begin());
    if (got[i] < 0 || agree[i][(size_t)got[i]] < .6 * agree[i][top]) got[i] = (int)top;
    if (agree[i][(size_t)got[i]] < .3) got[i] = -1;
  }

  // the moments each pad took: a vote per hit; one sound of its own goes before a whole stem
  struct Claim { std::map<size_t, int> by; };  // pad row -> votes
  std::map<std::pair<size_t, size_t>, Claim> claims;  // voice, event
  for (size_t i = 0; i < pads.size(); ++i) {
    if (got[i] < 0) continue;
    const size_t j = (size_t)got[i];
    for (double x : byPad[pads[i]]) {
      size_t e = 0;
      if (std::fabs(nearest(on[j], x - off, s.len, &e)) * sec < .11) ++claims[{j, e}].by[i];
    }
  }
  std::vector<std::vector<int>> mine(pads.size());
  std::vector<int> owner(s.slices.size(), -1);
  for (int whole = 0; whole < 2; ++whole)
    for (size_t j = 0; j < vs.size(); ++j) {
      if (vs[j].whole != (whole > 0)) continue;
      std::vector<std::pair<size_t, int>> taken;  // event, pad row
      for (size_t e = 0; e < vs[j].ev.size(); ++e)
        if (const auto c = claims.find({j, e}); c != claims.end()) {
          const auto w = std::max_element(c->second.by.begin(), c->second.by.end(), [](auto& a, auto& b) { return a.second < b.second; });
          if (w->second * 3 >= rounds) taken.push_back({e, (int)w->first});
        }
      if (taken.empty()) continue;
      for (size_t e = 0; e < vs[j].ev.size(); ++e) {  // a moment nobody hit goes with the one before it
        auto k = std::upper_bound(taken.begin(), taken.end(), e, [](size_t a, auto& b) { return a < b.first; });
        if (!heard[j][e] && (k == taken.begin() || std::prev(k)->first != e)) continue;  // but what can't be heard stays the song's
        const int who = k == taken.begin() ? taken.back().second : std::prev(k)->second;
        for (int i : vs[j].ev[e].slices) if (owner[(size_t)i] < 0) owner[(size_t)i] = who, mine[(size_t)who].push_back(s.slices[(size_t)i].id);
      }
    }
  for (size_t i = 0; i < pads.size(); ++i) {
    Link l;
    l.pad = pads[i];
    if (got[i] >= 0) {
      const Voice& v = vs[(size_t)got[i]];
      const double n = (double)byPad[pads[i]].size();
      l.stem = v.stem; l.kind = v.kind; l.note = v.note;
      l.sure = (float)(agree[i][(size_t)got[i]] * n / (n + .5));
      l.slices = mine[i];
    }
    out.links.push_back(std::move(l));
  }
  std::set<int> other;  // stems with something else than drums (kinds 0 to 3): the drums are one instrument, also when they come in two stems
  for (auto& x : s.slices) if (x.kind < 0 || x.kind > 3) other.insert(x.stem);
  out.shapes = shapesOf(pads, cols, rows, [&](int p) { const Link* l = out.of(p); return !l || l->sure <= .5f || l->stem < 0 ? -1 : other.count(l->stem) ? l->stem : 1000; });
  return out;
}

std::vector<Free> freePads(const Learned& l, int cols, int rows) {
  std::vector<Free> out;
  std::vector<char> inside((size_t)(cols * rows));
  for (auto& s : l.shapes) for (int p : s.holes) if (p >= 0 && p < cols * rows) inside[(size_t)p] = 1;
  for (int b = 0; b < cols * rows; ++b) {
    if (l.of(b)) continue;
    double best = 1e9;
    Free f{b, -1, 1, 0};
    for (auto& k : l.links) {
      if (k.pad < 0 || k.pad >= cols * rows || k.stem < 0) continue;
      const int dx = std::abs(k.pad % cols - b % cols), dy = k.pad / cols - b / cols;
      const double dist = std::hypot(dx, dy) + (dy > 0 ? .01 : 0);
      if (dist < best) best = dist, f.lead = k.pad, f.ring = std::max(dx, std::abs(dy));
    }
    if (f.lead < 0) break;
    const bool in = inside[(size_t)b];
    if (in) f.ring = 1;
    f.amount = (float)std::min(1., (in ? .15 : .5) + .2 * (best - 1));
    out.push_back(f);
  }
  return out;
}

Table::Table(const Section& s, const Learned& l, const std::vector<Vary>& v, int cols, int rows) : fLen(s.len) {
  std::map<int, const Slice*> byId;
  for (auto& x : s.slices) byId[x.id] = &x;
  std::set<int> taken;
  fVary = v;
  std::sort(fVary.begin(), fVary.end(), [](auto& a, auto& b) { return std::tie(a.of, a.amount, a.id) < std::tie(b.of, b.amount, b.id); });

  // the taken moments again, now from the slices: a pad's slices in a row, cut where the player hits
  for (auto& k : l.links) {
    if (k.pad < 0 || k.pad >= PADS || k.stem < 0) continue;
    Pad& p = fPad[(size_t)k.pad];
    p.sure = std::min(1.f, .4f + .6f * k.sure);
    std::vector<const Slice*> mine;
    for (int id : k.slices) if (const auto it = byId.find(id); it != byId.end()) mine.push_back(it->second), taken.insert(id);
    std::sort(mine.begin(), mine.end(), [](auto* a, auto* b) { return a->at < b->at; });
    p.voice0 = (int)fVoice.size();
    for (auto* x : mine) fVoice.push_back({x->at, x->id});
    if (mine.empty())  // it shares a sound that another pad took: it plays the same, as a variation
      for (auto& x : s.slices) if (x.stem == k.stem && (k.kind < 0 || x.kind == k.kind) && (k.note < 0 || x.note == k.note)) fVoice.push_back({x.at, x.id});
    std::sort(fVoice.begin() + p.voice0, fVoice.end(), [](auto& a, auto& b) { return a.at < b.at; });
    p.voices = (int)fVoice.size() - p.voice0;
    p.first = (int)fEvents.size();
    for (auto* x : mine) {
      if ((int)fEvents.size() == p.first || x->at - fEvents.back().at > kTogether) fEvents.push_back({x->at, 0, 0, (int)fRun.size(), 0, -1});
      fRun.push_back({x->id, x->at - fEvents.back().at});
      ++fEvents.back().n;
    }
    p.n = (int)fEvents.size() - p.first;
    for (int i = 0; i < p.n; ++i) {  // how far from its place a hit still means it: half way to the next one, a third of a beat at most
      Event& e = fEvents[(size_t)(p.first + i)];
      const double to = p.n > 1 ? wrap(fEvents[(size_t)(p.first + (i + 1) % p.n)].at - e.at, fLen) : fLen;
      const double from = p.n > 1 ? wrap(e.at - fEvents[(size_t)(p.first + (i + p.n - 1) % p.n)].at, fLen) : fLen;
      e.late = std::min(to / 2, 1. / 3); e.early = std::min(from / 2, 1. / 3);
    }
  }
  for (auto& x : s.slices) if (!taken.count(x.id)) fBacking.push_back(x.id);

  for (auto& f : freePads(l, cols, rows)) {
    if (f.pad >= PADS || f.lead >= PADS || fPad[(size_t)f.pad].voices || !fPad[(size_t)f.lead].voices) continue;
    Pad& p = fPad[(size_t)f.pad];
    p.lead = f.lead; p.ring = f.ring; p.amount = f.amount;
  }
}

Plays Table::hit(int pad, double beat, float you, float reach, int open, const Bias* bias) {
  Plays out;
  if (pad < 0 || pad >= PADS || !std::isfinite(beat)) return out;
  const Pad& p = fPad[(size_t)pad];
  const double x = wrap(beat, fLen);
  const long long round = (long long)std::floor(beat / fLen);
  if (p.n) {
    const auto b = fEvents.begin() + p.first, end = b + p.n;
    auto it = std::lower_bound(b, end, x, [](const Event& e, double t) { return e.at < t; });
    for (int k = 0; k < 2; ++k) {  // the one ahead, the one behind
      Event* e;
      double d;  // how late the hit is
      long long r = round;
      if (k == 0) { const bool over = it == end; e = over ? &*b : &*it; d = x - e->at - (over ? fLen : 0); r += over; if (-d > e->early) continue; }
      else { const bool under = it == b; e = under ? &*(end - 1) : &*std::prev(it); d = x - e->at + (under ? fLen : 0); r -= under; if (d > e->late) continue; }
      if (e->round == r) continue;  // it has sounded in this round: again is a variation
      e->round = r;
      const double wait = std::max(0., -d) * std::clamp((double)you, 0., 1.);
      out.kind = Plays::Song;
      out.room = std::min(e->early, e->late);  // the same both ways: else early hits count less than late ones, and the song drags
      out.sure = p.sure;
      out.place = (double)r * fLen + e->at;
      for (int i = 0; i < e->n && out.n < Plays::MAX; ++i) out.play[(size_t)out.n++] = {fRun[(size_t)(e->first + i)].slice, -1, wait + fRun[(size_t)(e->first + i)].after};
      return out;
    }
  }
  const Pad& from = p.lead >= 0 ? fPad[(size_t)p.lead] : p;
  if (!from.voices || (p.lead >= 0 && p.ring > open)) return out;
  // what its sound does at this place of the song: the one that began last
  const auto b = fVoice.begin() + from.voice0, end = b + from.voices;
  auto it = std::upper_bound(b, end, x + 1. / 3, [](double t, const Voice& v) { return t < v.at; });
  const int slice = it == b ? std::prev(end)->slice : std::prev(it)->slice;
  out.kind = Plays::Variation;
  out.n = 1;
  out.play[0] = {slice, -1, 0};
  const float want = reach < .5f ? p.amount * 2 * reach : p.amount + (1 - p.amount) * (2 * reach - 1);
  float best = p.lead >= 0 ? 1e9f : .1f;  // its own pad at another moment: the song's own sound, unless a very close one is there
  for (auto q = std::lower_bound(fVary.begin(), fVary.end(), slice, [](const Vary& a, int s) { return a.of < s; }); q != fVary.end() && q->of == slice; ++q) {
    float d = std::fabs(q->amount - want);
    if (bias && p.lead >= 0) {
      if (const int k = bias->varyAt(q->id); k >= 0) d -= .3f * bias->like[(size_t)k].load(std::memory_order_relaxed);
      if (bias->pinned(pad, slice) == q->id) d = -1;
    }
    if (d < best) best = d, out.play[0].vary = q->id;
  }
  return out;
}

}  // namespace fn::perform
