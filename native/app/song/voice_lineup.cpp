// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a lined-up voice after it was lined up (tighter, looser, one spot by hand, checked), and doubles worked out from one
// take. What it hears and sings: timing/lineup.h, timing/double.h. docs/native-ui/tempo-lineup.md.
//
// A clip keeps where its words lie in both recordings ("lup"), never in beats of the song. So each spot can be put anew at any time:
// the lead's place now, plus what is left of its own timing, plus what a hand moved. Markers set by hand between two spots go along.
#include <algorithm>
#include <cmath>
#include <set>

#include "edits.h"
#include "song/song.h"

namespace fn::song {
using fm::Seg;
using fm::Value;

Value turnDropped(Value c);  // song/turn.cpp

namespace {
double num(const Value& v, double d = 0) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
Value N(double v) { return Value::num(std::round(v * 1e6) / 1e6); }
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o, fm::key(k), std::move(v)); }
Value without(const Value& o, const char* k) { return o.find(k) ? fm::objWithout(o, fm::key(k)) : o; }
std::vector<Seg> clipPath(size_t t, size_t c) { return {Seg::key(fm::key("tracks")), Seg::idx((uint32_t)t), Seg::key(fm::key("clips")), Seg::idx((uint32_t)c)}; }
double along(const std::vector<std::pair<double, double>>& L, double x) {
  size_t i = 1;
  while (i + 1 < L.size() && L[i].first < x) ++i;
  return L[i - 1].second + (L[i].second - L[i - 1].second) * (x - L[i - 1].first) / std::max(1e-9, L[i].first - L[i - 1].first);
}
bool backwards(const Value& c) { const Value v = c.get("cd").get("rev"); return v.isBool() ? v.boolean() : num(v) != 0; }

Value settingValue(const Song::DoubleSetting& d, const std::string& lead) {
  fm::ObjBuilder o;
  o.set(fm::key("of"), Value::str(lead));
  o.set(fm::key("seed"), N(d.seed));
  o.set(fm::key("tight"), N(d.tight));
  o.set(fm::key("loose"), N(d.loose));
  o.set(fm::key("size"), N(d.size));
  o.set(fm::key("soft"), N(d.soft));
  return o.build();
}
}  // namespace

// ============================================================================================ what a lined-up clip keeps

Value Song::linedUpValue(const LinedUp& k) {
  fm::ObjBuilder o;
  o.set(fm::key("buf"), Value::str(k.buf));
  std::vector<Value> ids, ps;
  for (const std::string& l : k.leads) ids.push_back(Value::str(l));
  for (const WordSpot& p : k.spots) {
    fm::ObjBuilder q;
    q.set(fm::key("s"), N(p.s));
    q.set(fm::key("l"), N(p.l));
    q.set(fm::key("d"), N(p.d));
    if (p.o != 0) q.set(fm::key("o"), N(p.o));
    if (p.lead) q.set(fm::key("c"), N(p.lead));
    if (p.kind) q.set(fm::key("k"), N(p.kind));
    if (p.unsure) q.set(fm::key("u"), N(1));
    ps.push_back(q.build());
  }
  o.set(fm::key("of"), fm::makeArr(std::move(ids)));
  o.set(fm::key("tight"), N(k.tight));
  o.set(fm::key("t"), fm::makeArr(std::move(ps)));
  return o.build();
}

Song::LinedUp Song::linedUpOf(const std::string& id) const {
  LinedUp k;
  const Value c = clipValue(id), v = c.get("lup");
  if (!v.isObj() || text(v.get("buf")) != text(c.get("buf"))) return k;  // another recording: nothing of it is true any more
  k.buf = text(v.get("buf"));
  k.tight = std::clamp(num(v.get("tight"), 1), 0.0, 1.0);
  for (size_t i = 0; i < v.get("of").size(); ++i) k.leads.push_back(text(v.get("of").at(i)));
  for (size_t i = 0; i < v.get("t").size(); ++i) {
    const Value q = v.get("t").at(i);
    WordSpot p;
    p.s = num(q.get("s"));
    p.l = num(q.get("l"));
    p.d = num(q.get("d"));
    p.o = num(q.get("o"));
    p.lead = (int)num(q.get("c"));
    p.kind = (int)num(q.get("k"));
    p.unsure = num(q.get("u")) != 0;
    if (p.lead >= 0 && p.lead < (int)k.leads.size() && (k.spots.empty() || p.s > k.spots.back().s)) k.spots.push_back(p);
  }
  return k;
}

bool Song::lineUpAgain(const std::string& id, const LinedUp& k, const char* label, bool live) {
  int ti, ci;
  if (k.spots.empty() || !findClip(id, ti, ci) || held(id)) return false;
  const Value c = clipValue(id);
  if (backwards(c)) return false;
  const auto own = recordingLine(id);
  if (own.size() < 2) return false;
  std::vector<std::vector<std::pair<double, double>>> leads;
  for (const std::string& l : k.leads) leads.push_back(recordingLine(l));
  std::vector<std::pair<double, double>> ties;
  for (const WordSpot& p : k.spots) {
    const auto& L = leads[(size_t)p.lead];
    if (L.size() < 2) continue;  // that part of the lead is gone: the words that followed it stay where they are
    ties.push_back({along(own, p.s), std::max(0.0, along(L, p.l) + (1 - k.tight) * p.d + p.o)});
  }
  if (ties.empty()) return false;
  const Value now = with(linedUp(c, ties, 1), "lup", linedUpValue(k));
  if (fm::equal(now, c)) return false;
  fm::Tx t = tx(label, live);
  t.set(clipPath((size_t)ti, (size_t)ci), now);
  fWarpEach = true;  // the lead stays as it is
  const bool ok = done(t, live);
  fWarpEach = false;
  return ok;
}

bool Song::tightenLineUp(const std::string& id, double tight, bool live) {
  LinedUp k = linedUpOf(id);
  k.tight = std::clamp(tight, 0.0, 1.0);
  return lineUpAgain(id, k, "How tight", live);
}

bool Song::moveSpot(const std::string& id, size_t i, double off, bool live) {
  LinedUp k = linedUpOf(id);
  if (i >= k.spots.size() || !std::isfinite(off)) return false;
  // between its neighbours, and never so close that the sound between them is torn
  auto place = [&](const WordSpot& p) {
    const auto L = p.lead < (int)k.leads.size() ? recordingLine(k.leads[(size_t)p.lead]) : std::vector<std::pair<double, double>>{};
    return L.size() < 2 ? NAN : along(L, p.l) + (1 - k.tight) * p.d + p.o;
  };
  WordSpot& p = k.spots[i];
  p.o = 0;
  const double at = place(p);
  if (std::isnan(at)) return false;
  double lo = -1e9, hi = 1e9;
  if (i > 0) if (const double b = place(k.spots[i - 1]); !std::isnan(b)) lo = b + 0.3 * (p.s - k.spots[i - 1].s) - at;
  if (i + 1 < k.spots.size()) if (const double b = place(k.spots[i + 1]); !std::isnan(b)) hi = b - 0.3 * (k.spots[i + 1].s - p.s) - at;
  if (lo > hi) lo = hi = 0;
  p.o = std::clamp(off, lo, hi);
  p.unsure = false;
  return lineUpAgain(id, k, "Move word", live);
}

bool Song::checkSpot(const std::string& id, size_t i) {
  LinedUp k = linedUpOf(id);
  int ti, ci;
  if (i >= k.spots.size() || !k.spots[i].unsure || !findClip(id, ti, ci)) return false;
  k.spots[i].unsure = false;
  fm::Tx t = tx("Word checked", false);
  t.set(clipPath((size_t)ti, (size_t)ci), with(clipValue(id), "lup", linedUpValue(k)));
  return done(t, false);
}

// ============================================================================================ doubles worked out from one take

std::vector<std::string> Song::addDoubles(const std::string& id, const std::vector<NewDouble>& list) {
  int ti, ci;
  if (!findClip(id, ti, ci) || tracks[(size_t)ti].clips[(size_t)ci].midi || list.empty()) return {};
  std::vector<std::string> made;
  fm::Tx t = tx("Double vocal", false);
  const Value all = t.root().get("tracks"), T = all.at((size_t)ti);
  std::vector<Value> rows;
  for (size_t i = 0; i < all.size(); ++i) rows.push_back(all.at(i));
  size_t at = (size_t)ti + 1;
  for (const NewDouble& d : list) {
    const auto a = audio.find(d.buf);
    if (a == audio.end() || a->second.sr <= 0) continue;
    std::vector<Value> cl;
    const std::string rg = "rg" + fm::edits::newId();
    for (const std::string& q : chainOf(id)) {
      int t2, c2;
      if (!findClip(q, t2, c2)) continue;
      Value c = T.get("clips").at((size_t)c2);
      // the lead's place, length, fades and warp; its sound and its place in the mix are its own
      for (const char* k : {"link", "cdu", "mute", "wg", "lup", "dbl", "vers", "ver", "note"}) c = without(c, k);
      c = turnDropped(c);
      const std::string cid = "c" + fm::edits::newId();
      c = with(with(with(c, "id", Value::str(cid)), "name", Value::str(d.name)), "buf", Value::str(d.buf));
      c = with(with(c, "dur", N((double)a->second.len / a->second.sr)), "gain", N(num(c.get("gain")) + d.db));
      if (c.find("rg")) c = with(c, "rg", Value::str(rg));
      LinedUp k;
      k.buf = d.buf;
      k.leads = {q};
      k.tight = 0;  // as it was sung; its own closeness is in the sound
      k.spots = d.spots;
      if (!k.spots.empty()) c = with(c, "lup", linedUpValue(k));
      cl.push_back(with(c, "dbl", settingValue(d.set, q)));
      made.push_back(cid);
    }
    fm::ObjBuilder o;
    o.set(fm::key("id"), Value::str("t" + fm::edits::newId()));
    o.set(fm::key("kind"), Value::str("audio"));
    o.set(fm::key("name"), Value::str(d.name));
    o.set(fm::key("pan"), N(std::clamp(d.pan, -1.0, 1.0)));
    o.set(fm::key("fx"), fm::makeArr({}));
    Value n = o.build();
    for (const char* k : {"color", "vol", "sends", "sendPre", "out", "grp"})
      if (const Value v = T.get(k); v.tag() != Value::Null) n = with(n, k, v);
    rows.insert(rows.begin() + (long)at++, with(n, "clips", fm::makeArr(std::move(cl))));
  }
  if (made.empty()) return {};
  t.set({Seg::key(fm::key("tracks"))}, fm::makeArr(std::move(rows)));
  if (!done(t, false)) return {};
  return made;
}

bool Song::redoDouble(const std::string& id, const NewDouble& d) {
  int ti, ci;
  std::string lead;
  DoubleSetting was;
  const auto a = audio.find(d.buf);
  if (!findClip(id, ti, ci) || held(id) || !doubleOf(id, lead, was) || a == audio.end() || a->second.sr <= 0) return false;
  fm::Tx t = tx("Double settings", false);
  for (const std::string& q : chainOf(id)) {
    int t2, c2;
    if (!findClip(q, t2, c2) || !doubleOf(q, lead, was)) continue;
    const LinedUp old = linedUpOf(q);
    Value c = with(with(clipValue(q), "buf", Value::str(d.buf)), "dur", N((double)a->second.len / a->second.sr));
    if (!old.spots.empty() && c.get("warp").get("pts").isArr()) {  // the old sound's words are elsewhere: their markers go
      std::vector<WarpPt> w = warpPts(c.get("warp"));
      const auto keep = [&](const WarpPt& m) { return std::none_of(old.spots.begin(), old.spots.end(), [&](const WordSpot& p) { return std::fabs(p.s - m.s) < .002; }); };
      std::vector<WarpPt> r;
      for (size_t i = 0; i < w.size(); ++i) if (i == 0 || i + 1 == w.size() || keep(w[i])) r.push_back(w[i]);
      carryKinds(w, r);
      c = with(c, "warp", with(c.get("warp"), "pts", warpPtsValue(r)));
    }
    LinedUp k;
    k.buf = d.buf;
    k.leads = {lead};
    k.tight = old.spots.empty() ? 0 : old.tight;
    k.spots = d.spots;
    for (WordSpot& p : k.spots)  // what a hand moved stays moved
      for (const WordSpot& o : old.spots) if (o.kind == p.kind && std::fabs(o.l - p.l) < 1e-4) p.o = o.o;
    c = with(k.spots.empty() ? without(c, "lup") : with(c, "lup", linedUpValue(k)), "dbl", settingValue(d.set, lead));
    t.set(clipPath((size_t)t2, (size_t)c2), c);
  }
  if (!done(t, false)) return false;
  // where words were pulled, they are pulled again in the new sound, in the same undo step
  for (const std::string& q : chainOf(id)) {
    const LinedUp k = linedUpOf(q);
    if (k.tight <= 0 && std::none_of(k.spots.begin(), k.spots.end(), [](const WordSpot& p) { return p.o != 0; })) continue;
    amendNext();
    if (!lineUpAgain(q, k, "Double settings", false)) amendNext(false);
  }
  return true;
}

bool Song::mixDoubles(const std::vector<DoubleMix>& list, const char* label, bool live) {
  fm::Tx t = tx(label, live);
  bool any = false;
  auto put = [&](const std::vector<Seg>& at, const Value& was, const Value& now) { if (!fm::equal(was, now)) { t.set(at, now); any = true; } };
  for (const DoubleMix& m : list) for (const std::string& q : chainOf(m.clip)) {
    int ti, ci;
    if (!findClip(q, ti, ci) || held(q)) continue;
    if (std::isfinite(m.pan)) {
      const Value T = t.root().get("tracks").at((size_t)ti);
      put({Seg::key(fm::key("tracks")), Seg::idx((uint32_t)ti)}, T, with(T, "pan", N(std::clamp(m.pan, -1.0, 1.0))));
    }
    const Value was = t.root().get("tracks").at((size_t)ti).get("clips").at((size_t)ci);
    Value c = was;
    if (std::isfinite(m.db)) c = with(c, "gain", N(std::clamp(m.db, -60.0, 24.0)));
    if (std::isfinite(m.soft)) {
      auto obj = [](const Value& v) { return v.isObj() ? v : fm::ObjBuilder().build(); };
      const Value cd = obj(c.get("cd")), sp = obj(cd.get("sp")), rp = obj(sp.get("rp")), e = obj(rp.get("ess"));
      Value now = without(rp, "ess");
      if (m.soft >= .5) now = with(rp, "ess", with(with(e, "on", Value::boolean(true)), "p", with(with(with(obj(e.get("p")), "f", N(4500)), "th", N(-45)), "r", N(m.soft))));
      if (m.soft >= .5 || rp.find("ess")) c = with(c, "cd", with(cd, "sp", with(sp, "rp", now)));
    }
    put(clipPath((size_t)ti, (size_t)ci), was, c);
  }
  return any && done(t, live);
}

bool Song::doubleOf(const std::string& id, std::string& lead, DoubleSetting& s) const {
  const Value v = clipValue(id).get("dbl");
  if (!v.isObj()) return false;
  lead = text(v.get("of"));
  s = {};
  s.seed = num(v.get("seed"), s.seed);
  s.tight = num(v.get("tight"), s.tight);
  s.loose = num(v.get("loose"), s.loose);
  s.size = num(v.get("size"), s.size);
  s.soft = num(v.get("soft"), s.soft);
  return true;
}

}  // namespace fn::song
