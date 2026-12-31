// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the tracks of a group edited together (31 Dec 2026), for one take on several microphones.
//   track.editAll = true on a group: its tracks, those of the groups inside it too, are one edit group (the outermost one counts).
//   Clips of its tracks that play at the same time are one set (Clip::bond, worked out in holdFlags): picked, moved, slipped, copied
//   and deleted together. A cut on one track goes through all of them, a trim or a fade counts for the clips with the same edge, a
//   warp marker moves in every recording. So nothing drifts apart. Each clip keeps its own gain.
// Tied clips (song/clip_hold.cpp) are sets too, across any tracks; both are worked out here.
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "edits.h"
#include "scene.h"
#include "song/song.h"

namespace fn::song {
using fm::Seg;
using fm::Value;

namespace {
constexpr double kEdge = 0.02;  // beats: ends this close are the same end
constexpr double kSame = 0.9;   // clips that share this much of the longer one are the same piece, whatever their ends do

struct Span { double a, b; };
Span spanOf(const Track& t, const Clip& c) {  // a repeated clip is one
  Span s{c.start, c.start + c.len};
  if (c.chain >= 0) for (const Clip& k : t.clips) if (k.chain == c.chain) { s.a = std::min(s.a, k.start); s.b = std::max(s.b, k.start + k.len); }
  return s;
}
double shared(const Span& x, const Span& y) { return std::min(x.b, y.b) - std::max(x.a, y.a); }
}  // namespace

void Song::holdFlags() {
  std::map<std::string, size_t> at;
  for (size_t i = 0; i < tracks.size(); ++i) at[tracks[i].id] = i;
  bool any = false;
  for (Track& t : tracks) {
    t.editIn.clear();
    std::string g = t.group ? "" : t.grp;
    for (int n = 0; !g.empty() && n < 12; ++n) {
      const auto it = at.find(g);
      if (it == at.end()) break;
      if (tracks[it->second].editAll) t.editIn = g;  // the outermost one
      g = tracks[it->second].grp;
    }
    any |= !t.editIn.empty();
    for (const Clip& c : t.clips) any |= !c.tie.empty();
  }
  if (!any) return;

  struct One { Span s; size_t track; std::vector<Clip*> clips; };  // a repeated clip counts once
  std::vector<One> all;
  std::map<std::string, std::vector<size_t>> ties, groups;
  for (size_t i = 0; i < tracks.size(); ++i) {
    std::map<int, size_t> chains;
    for (Clip& c : tracks[i].clips) {
      if (c.tie.empty() && tracks[i].editIn.empty()) continue;
      size_t n = all.size();
      if (c.chain >= 0) n = chains.emplace(c.chain, n).first->second;
      if (n == all.size()) {
        all.push_back({{c.start, c.start + c.len}, i, {}});
        if (!tracks[i].editIn.empty()) groups[tracks[i].editIn].push_back(n);
      }
      One& o = all[n];
      o.s = {std::min(o.s.a, c.start), std::max(o.s.b, c.start + c.len)};
      o.clips.push_back(&c);
      if (!c.tie.empty()) if (auto& v = ties[c.tie]; v.empty() || v.back() != n) v.push_back(n);
    }
  }
  std::vector<size_t> up(all.size());
  std::iota(up.begin(), up.end(), size_t(0));
  auto root = [&](size_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; };
  auto join = [&](size_t a, size_t b) { up[root(a)] = root(b); };
  for (auto& [id, v] : ties) {
    if (v.size() < 2) continue;
    for (size_t i : v) { join(i, v[0]); for (Clip* c : all[i].clips) if (c->tie == id) c->tied = true; }
  }
  for (auto& [id, v] : groups) {
    std::sort(v.begin(), v.end(), [&](size_t a, size_t b) { return all[a].s.a < all[b].s.a; });
    for (size_t i = 0; i < v.size(); ++i)
      for (size_t j = i + 1; j < v.size() && all[v[j]].s.a < all[v[i]].s.b; ++j) {
        const One &x = all[v[i]], &y = all[v[j]];  // more than half of the shorter one: a crossfade's overlap ties nothing
        if (x.track != y.track && shared(x.s, y.s) > .5 * std::min(x.s.b - x.s.a, y.s.b - y.s.a)) join(v[i], v[j]);
      }
  }
  std::vector<int> size(all.size(), 0);
  std::vector<char> lock(all.size(), 0);
  for (size_t i = 0; i < all.size(); ++i) {
    ++size[root(i)];
    for (const Clip* c : all[i].clips) if (c->lock) lock[root(i)] = 1;
  }
  for (size_t i = 0; i < all.size(); ++i)
    if (const size_t r = root(i); size[r] > 1) for (Clip* c : all[i].clips) { c->bond = (int)r; c->held = lock[r]; }
}

std::vector<std::string> Song::tiedTo(const std::string& id) const {
  int ti, ci;
  if (!findClip(id, ti, ci)) return {};
  const int bond = tracks[(size_t)ti].clips[(size_t)ci].bond;
  if (bond < 0) return chainOf(id);
  std::vector<std::string> r;
  for (const Track& t : tracks) for (const Clip& k : t.clips) if (k.bond == bond) r.push_back(k.id);
  return r;
}

std::vector<std::string> Song::editMates(const std::string& id, int edge) const {
  int ti, ci;
  if (!findClip(id, ti, ci)) return {};
  const Track& T = tracks[(size_t)ti];
  const Clip& c = T.clips[(size_t)ci];
  std::vector<std::string> r{id};
  if (T.editIn.empty() || c.bond < 0) return r;
  const Span me = spanOf(T, c);
  for (const Track& t : tracks) {
    if (t.editIn != T.editIn) continue;
    std::set<int> chains;
    for (const Clip& k : t.clips) {
      if (k.id == id || k.bond != c.bond || (c.chain >= 0 && k.chain == c.chain)) continue;
      if (k.chain >= 0 && !chains.insert(k.chain).second) continue;
      if (edge >= 0) {
        const Span s = spanOf(t, k);
        const bool same = std::fabs(edge ? s.b - me.b : s.a - me.a) < kEdge || shared(me, s) > kSame * std::max(me.b - me.a, s.b - s.a);
        if (!same) continue;
      }
      r.push_back(k.id);
    }
  }
  return r;
}

std::vector<int> Song::editTracks(int track) const {
  if (track < 0 || track >= (int)tracks.size()) return {};
  const std::string& g = tracks[(size_t)track].editIn;
  if (g.empty()) return {track};
  std::vector<int> r;
  for (size_t i = 0; i < tracks.size(); ++i) if (tracks[i].editIn == g) r.push_back((int)i);
  return r;
}

int Song::editGroupOf(int track) const {
  if (track < 0 || track >= (int)tracks.size()) return -1;
  const Track& t = tracks[(size_t)track];
  if (!t.editIn.empty()) return trackIndex(t.editIn);
  return t.group ? track : trackIndex(t.grp);
}

bool Song::setEditAll(int group, bool on) {
  if (group < 0 || group >= (int)tracks.size() || !tracks[(size_t)group].group || tracks[(size_t)group].editAll == on) return false;
  const fm::Path p{Seg::key(fm::key("tracks")), Seg::idx((uint32_t)group)};
  fm::Tx t = fStore.begin(on ? "Edit tracks together" : "Edit tracks one by one");
  const Value v = t.root().get("tracks").at((size_t)group);
  t.set(p, on ? fm::objWith(v, fm::key("editAll"), Value::boolean(true)) : fm::objWithout(v, fm::key("editAll")));
  return t.commit();
}

}  // namespace fn::song
