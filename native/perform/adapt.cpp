// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: adapting in Perform (see adapt.h).
#include "perform/adapt.h"

#include <algorithm>
#include <cmath>

namespace fn::perform {

static constexpr double kSame = .15;      // beats: the same place of the loop
static constexpr int kRounds = 3;         // a free pad's place, played so often, is meant
static constexpr long long kKeep = 4;     // rounds that are looked at
static constexpr double kMost = .04;      // seconds: more than that is another place, not a habit

static double off(double a, double b, double len) { double d = std::fmod(a - b, len); if (d > len / 2) d -= len; if (d < -len / 2) d += len; return d; }

void Adapt::load(const Section* s, const std::vector<Vary>& v) {
  fSong = s;
  fBias = std::make_shared<Bias>(s ? s->slices : std::vector<Slice>{}, v);
  fLike.assign(fBias->varies.size(), 0);
  mapped();
}

void Adapt::start() { unpin(); fFree.clear(); fOffer = {}; fRound = 0; }

void Adapt::unpin() {
  fPins.clear();
  if (fBias) for (auto& p : fBias->pin) p.store(-1, std::memory_order_relaxed);
}

void Adapt::like(float keep) { for (auto& x : fLike) x *= keep; show(); }

// what the sound thread reads: nothing of what is switched off
void Adapt::show() {
  if (!fBias) return;
  double mean = 0;
  int n = 0;
  for (auto& [p, t] : fPads) mean += t.late * t.n, n += t.n;
  if (n) mean /= n;  // only the difference between pads: what all have in common the clock knows itself
  for (int p = 0; p < Bias::PADS; ++p) {
    const auto it = fPads.find(p);
    const double x = it == fPads.end() || !timing() ? 0 : (it->second.late - mean) * it->second.n / (it->second.n + 8.);
    fBias->late[(size_t)p].store((float)std::clamp(x, -kMost, kMost), std::memory_order_relaxed);
  }
  for (size_t i = 0; i < fLike.size(); ++i) fBias->like[i].store(variants() ? fLike[i] : 0, std::memory_order_relaxed);
  if (!variants()) unpin();
}

void Adapt::newRound(long long r) {
  fRound = r;
  for (auto& [pad, pins] : fPins)
    std::erase_if(pins, [&, p = pad](const Pin& x) {
      if (r - x.round <= 2) return false;
      if (auto* at = fBias->pinOf(p, x.slice)) at->store(-1, std::memory_order_relaxed);
      return true;
    });
  std::erase_if(fFree, [&](const Hit& h) { return r - (long long)std::floor(h.at / fSong->len) > kKeep; });
  like(.95f);
}

void Adapt::hit(const Learned& l, int pad, double beat, double bpm, Plays::Kind kind, int slice, int vary, float vel) {
  if (!fSong || pad < 0 || pad >= Bias::PADS || kind == Plays::Nothing || !(beat >= 0)) return;
  const double len = fSong->len;
  if (const auto r = (long long)std::floor(beat / len); r > fRound) newRound(r);
  if (kind == Plays::Song) {
    const auto s = std::find_if(fSong->slices.begin(), fSong->slices.end(), [&](auto& x) { return x.id == slice; });
    if (s == fSong->slices.end() || !(bpm > 0)) return;
    const double d = off(beat, s->at, len) * 60 / bpm;
    if (std::fabs(d) > .09) return;
    fRecent.push_back(d);
    if (fRecent.size() > 12) fRecent.erase(fRecent.begin());
    if (fRecent.size() < 6) return;
    double mean = 0;
    for (double x : fRecent) mean += x;
    Timing& t = fPads[pad];
    t.n = std::min(t.n + 1, 24);
    t.late += (std::clamp(d - mean / (double)fRecent.size(), -kMost, kMost) - t.late) / t.n;
    show();
    return;
  }
  if (l.of(pad)) return;  // its own pad at another moment
  fFree.push_back({pad, beat, vel});
  if (vary < 0 || !variants()) return;
  auto& pins = fPins[pad];
  const auto it = std::find_if(pins.begin(), pins.end(), [&](const Pin& p) { return p.slice == slice; });
  if (it == pins.end()) pins.push_back({slice, vary, beat, fRound});
  else {
    if (it->vary == vary && it->round < fRound && std::fabs(off(beat, it->at, len)) < kSame)
      if (const int i = fBias->varyAt(vary); i >= 0) fLike[(size_t)i] = std::min(1.f, fLike[(size_t)i] + .34f);
    it->vary = vary; it->at = beat; it->round = fRound;
  }
  if (auto* at = fBias->pinOf(pad, slice)) at->store(vary, std::memory_order_relaxed);
  show();
}

bool Adapt::look(const Learned& l, double beat) {
  if (!fSong) return false;
  if (const auto r = (long long)std::floor(beat / fSong->len); r > fRound) newRound(r);
  if (!shapes()) return false;
  const double len = fSong->len;
  // the pads that do the same in every round
  std::map<int, std::vector<double>> by;
  for (auto& h : fFree) by[h.pad].push_back(h.at);
  std::vector<int> steady, coming;  // coming: it has begun to repeat, a round more and it is steady too
  for (auto& [pad, at] : by) {
    int again = 0, twice = 0;
    for (double a : at) {
      std::set<long long> rounds;
      for (double b : at) if (std::fabs(off(a, b, len)) < kSame) rounds.insert((long long)std::floor((b + kSame) / len));
      again += (int)rounds.size() >= kRounds;
      twice += (int)rounds.size() >= kRounds - 1;
    }
    if (again * 10 >= (int)at.size() * 6) steady.push_back(pad);
    else if (twice * 10 >= (int)at.size() * 6) coming.push_back(pad);
  }
  if (fOffer.any()) {  // it stands for as long as it is played
    if (std::any_of(fOffer.shape.pads.begin(), fOffer.shape.pads.end(), [&](int p) { return by.count(p) > 0; })) return false;
    fOffer = {};
    return true;
  }
  if (steady.size() < 2) return false;
  // only what no pad has yet: a mapped pad never loses a sound
  Section rest = *fSong;
  std::set<int> taken;
  for (auto& k : l.links) taken.insert(k.slices.begin(), k.slices.end());
  std::erase_if(rest.slices, [&](const Slice& s) { return taken.count(s.id) > 0; });
  if (rest.slices.empty()) return false;
  auto near = [&](const Shape& s) { return std::any_of(coming.begin(), coming.end(), [&](int c) { return std::any_of(s.pads.begin(), s.pads.end(), [&](int p) { return std::abs(p % 8 - c % 8) < 2 && std::abs(p / 8 - c / 8) < 2; }); }); };
  for (auto& s : shapesOf(steady, 8, 8)) {
    if (s.pads.size() < 2 || fRefused.count(s.pads) || near(s)) continue;
    std::vector<Hit> hits;
    for (auto& h : fFree) if (std::binary_search(s.pads.begin(), s.pads.end(), h.pad)) hits.push_back(h);
    auto got = learn(rest, hits, 8, 8);
    if (got.links.size() != s.pads.size() || !std::all_of(got.links.begin(), got.links.end(), [](const Link& k) { return k.sure >= .5f && k.stem >= 0 && !k.slices.empty(); })) continue;
    fOffer = {s, std::move(got.links)};
    return true;
  }
  return false;
}

Offer Adapt::take(std::vector<Hit>& hits) {
  for (auto& h : fFree) if (std::binary_search(fOffer.shape.pads.begin(), fOffer.shape.pads.end(), h.pad)) hits.push_back(h);
  std::erase_if(fFree, [&](const Hit& h) { return std::binary_search(fOffer.shape.pads.begin(), fOffer.shape.pads.end(), h.pad); });
  return std::exchange(fOffer, {});
}
void Adapt::refuse() { if (fOffer.any()) fRefused.insert(fOffer.shape.pads); fOffer = {}; }

}  // namespace fn::perform
