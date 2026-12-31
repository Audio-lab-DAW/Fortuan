// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see score.h.
#include "video/score.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/ui/theme.h"
#include "edits.h"
#include "song/song.h"

namespace fn::video {
using fm::Value;
namespace {
const char* kKindIds[kKinds] = {"cut", "action", "title", "speech", "feeling", "silence"};
const char* kKindNames[kKinds] = {"Cut", "Action", "Title", "Speech", "Feeling", "Silence"};
const char* kSoundIds[kSounds] = {"effect", "foley", "ambience", "speech", "music"};
const char* kSoundNames[kSounds] = {"Effects", "Foley", "Ambience", "Speech", "Music"};
double num(const Value& v, double d = 0) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : ""; }
bool yes(const Value& v) { return v.isBool() && v.boolean(); }
Value N(double v) { return Value::num(std::round(v * 1e6) / 1e6); }
template <class T> T pick(const std::string& s, const char* const* ids, int n, T other) {
  for (int i = 0; i < n; ++i) if (s == ids[i]) return (T)i;
  return other;
}
}  // namespace

const char* kindId(Kind k) { return kKindIds[(int)k]; }
const char* kindName(Kind k) { return kKindNames[(int)k]; }
const char* soundId(Sound s) { return kSoundIds[(int)s]; }
const char* soundName(Sound s) { return kSoundNames[(int)s]; }
SkColor kindCol(const ui::Theme& t, Kind k) {
  static const SkColor c[kKinds] = {0xff8fa8c4, 0xffff9a45, 0xffb58cff, 0xff45c4d9, 0xffff7fb0, 0xffc9ccd4};  // colour: what kind of moment it is, the same in every theme
  return t.trackCol(c[(int)k]);
}
SkColor soundCol(const ui::Theme& t, Sound s) {
  static const SkColor c[kSounds] = {0xffff9a45, 0xffd9b04a, 0xff6fc48a, 0xff45c4d9, 0xff7f9cff};  // colour: what kind of sound it is, the same in every theme
  return t.trackCol(c[(int)s]);
}

Score Score::of(const Value& v) {
  Score r;
  if (!v.isObj()) return r;
  r.path = text(v.get("path"));
  r.name = text(v.get("name"));
  r.dur = std::max(0.0, num(v.get("dur")));
  r.on = r.dur > 0;
  r.at = std::max(0.0, num(v.get("at")));
  r.fps = std::clamp(num(v.get("fps"), 25), 1.0, 1000.0);
  r.tc = num(v.get("tc"), -1);
  r.w = (int)num(v.get("w"));
  r.h = (int)num(v.get("h"));
  r.sound = yes(v.get("snd"));
  r.lufs = std::clamp(num(v.get("lufs"), -14), -60.0, 0.0);
  r.room = !v.get("room").isBool() || yes(v.get("room"));
  const Value C = v.get("cuts"), M = v.get("moments"), S = v.get("sounds"), E = v.get("mood");
  for (size_t i = 0; i < C.size(); ++i) if (const double s = num(C.at(i), -1); s > 0 && s < r.dur) r.cuts.push_back(s);
  for (size_t i = 0; i < M.size(); ++i) {
    const Value o = M.at(i);
    Moment m;
    m.id = text(o.get("id"));
    m.name = text(o.get("name"));
    m.kind = pick(text(o.get("kind")), kKindIds, kKinds, Kind::Action);
    m.s = std::clamp(num(o.get("s")), 0.0, r.dur);
    m.len = std::max(0.0, num(o.get("len")));
    m.must = yes(o.get("must"));
    if (!m.id.empty()) r.moments.push_back(std::move(m));
  }
  for (size_t i = 0; i < S.size(); ++i) {
    const Value o = S.at(i);
    Need n;
    n.id = text(o.get("id"));
    n.name = text(o.get("name"));
    n.kind = pick(text(o.get("kind")), kSoundIds, kSounds, Sound::Effect);
    n.a = std::clamp(num(o.get("a")), 0.0, r.dur);
    n.b = std::clamp(num(o.get("b")), n.a, r.dur);
    n.done = yes(o.get("done"));
    if (!n.id.empty()) r.needs.push_back(std::move(n));
  }
  for (size_t i = 0; i < E.size(); ++i) if (E.at(i).size() >= 2) r.mood.push_back({std::clamp(num(E.at(i).at(0)), 0.0, r.dur), std::clamp(num(E.at(i).at(1)), 0.0, 1.0)});
  r.sort();
  return r;
}

Value Score::value() const {
  fm::ObjBuilder o;
  auto set = [](fm::ObjBuilder& b, const char* k, Value v) { b.set(fm::key(k), std::move(v)); };
  set(o, "path", Value::str(path));
  set(o, "name", Value::str(name));
  set(o, "at", N(at));
  set(o, "dur", N(dur));
  set(o, "fps", N(fps));
  set(o, "w", N(w));
  set(o, "h", N(h));
  if (tc >= 0) set(o, "tc", N(tc));
  set(o, "snd", Value::boolean(sound));
  set(o, "lufs", N(lufs));
  if (!room) set(o, "room", Value::boolean(false));
  std::vector<Value> c, m, n, e;
  for (double s : cuts) c.push_back(N(s));
  for (const Moment& q : moments) {
    fm::ObjBuilder b;
    set(b, "id", Value::str(q.id));
    set(b, "kind", Value::str(kindId(q.kind)));
    set(b, "name", Value::str(q.name));
    set(b, "s", N(q.s));
    if (q.len > 0) set(b, "len", N(q.len));
    if (q.must) set(b, "must", Value::boolean(true));
    m.push_back(b.build());
  }
  for (const Need& q : needs) {
    fm::ObjBuilder b;
    set(b, "id", Value::str(q.id));
    set(b, "kind", Value::str(soundId(q.kind)));
    set(b, "name", Value::str(q.name));
    set(b, "a", N(q.a));
    set(b, "b", N(q.b));
    if (q.done) set(b, "done", Value::boolean(true));
    n.push_back(b.build());
  }
  for (const Mood& q : mood) e.push_back(fm::makeArr({N(q.s), N(q.v)}));
  set(o, "cuts", fm::makeArr(std::move(c)));
  set(o, "moments", fm::makeArr(std::move(m)));
  set(o, "sounds", fm::makeArr(std::move(n)));
  set(o, "mood", fm::makeArr(std::move(e)));
  return o.build();
}

void Score::sort() {
  std::sort(cuts.begin(), cuts.end());
  std::stable_sort(moments.begin(), moments.end(), [](const Moment& a, const Moment& b) { return a.s < b.s; });
  std::stable_sort(needs.begin(), needs.end(), [](const Need& a, const Need& b) { return a.a < b.a; });
  std::stable_sort(mood.begin(), mood.end(), [](const Mood& a, const Mood& b) { return a.s < b.s; });
}
int Score::moment(const std::string& id) const {
  for (size_t i = 0; i < moments.size(); ++i) if (moments[i].id == id) return (int)i;
  return -1;
}
int Score::need(const std::string& id) const {
  for (size_t i = 0; i < needs.size(); ++i) if (needs[i].id == id) return (int)i;
  return -1;
}
int Score::musts() const { return (int)std::count_if(moments.begin(), moments.end(), [](const Moment& m) { return m.must; }); }
int Score::open() const { return (int)std::count_if(needs.begin(), needs.end(), [](const Need& n) { return !n.done; }); }
double Score::frame(double s) const { return std::clamp(std::round(s * fps) / fps, 0.0, dur); }
double Score::shotStart(double s) const {
  double r = 0;
  for (double c : cuts) if (c <= s + 1e-6) r = c;
  return r;
}
double Score::shotEnd(double s) const {
  for (double c : cuts) if (c > s + 1e-6) return c;
  return dur;
}
double Score::moodAt(double s) const {
  if (mood.empty()) return -1;
  if (s <= mood.front().s) return mood.front().v;
  for (size_t i = 1; i < mood.size(); ++i)
    if (s <= mood[i].s) return mood[i - 1].v + (mood[i].v - mood[i - 1].v) * (s - mood[i - 1].s) / std::max(1e-9, mood[i].s - mood[i - 1].s);
  return mood.back().v;
}
std::string Score::clock(double s) const {
  const int per = std::max(1, (int)std::lround(fps));
  const long f = std::lround(std::max(0.0, s) * fps), off = tc >= 0 ? std::lround(tc * per) : 0, n = f + off;
  const long sec = n / per;
  char t[48];
  if (tc >= 0 || sec >= 3600) std::snprintf(t, sizeof t, "%02ld:%02ld:%02ld:%02ld", sec / 3600, sec / 60 % 60, sec % 60, n % per);
  else std::snprintf(t, sizeof t, "%ld:%02ld:%02ld", sec / 60, sec % 60, n % per);
  return t;
}

std::string newId() { return fm::edits::newId(); }
bool keep(song::Song& S, const Score& sc, const char* label) {
  const uint64_t was = S.version;
  S.setSongKey("video", sc.on ? sc.value() : Value(), label);
  return S.version != was;
}

// ============================================================================================ a new cut of the film

namespace {
double unlike(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {  // 0 = the same picture, 255 = black and white
  if (a.empty() || a.size() != b.size()) return 255;
  double d = 0;
  for (size_t i = 0; i < a.size(); ++i) d += std::abs((int)a[i] - (int)b[i]);
  return d / (double)a.size();
}
}  // namespace

// The best pairing is worked out over the whole film at once: shots that stand in the same order cost nothing extra, one that
// was moved to another place is found afterwards among what is left.
std::vector<Match> matchShots(const std::vector<Shot>& was, const std::vector<Shot>& now) {
  constexpr double kSame = 14, kAlone = 16;  // how unlike a pair may be; what a shot without a partner costs
  const size_t n = was.size(), m = now.size();
  auto cost = [&](size_t i, size_t j) {
    const double d = unlike(was[i].look, now[j].look), la = was[i].b - was[i].a, lb = now[j].b - now[j].a;
    return d > kSame ? 1e9 : d + 6 * std::fabs(la - lb) / std::max(0.1, std::max(la, lb));
  };
  std::vector<double> D((n + 1) * (m + 1), 0);
  auto at = [&](size_t i, size_t j) -> double& { return D[i * (m + 1) + j]; };
  for (size_t i = 1; i <= n; ++i) at(i, 0) = (double)i * kAlone;
  for (size_t j = 1; j <= m; ++j) at(0, j) = (double)j * kAlone;
  for (size_t i = 1; i <= n; ++i)
    for (size_t j = 1; j <= m; ++j) at(i, j) = std::min({at(i - 1, j) + kAlone, at(i, j - 1) + kAlone, at(i - 1, j - 1) + cost(i - 1, j - 1)});
  std::vector<int> to(n, -1), from(m, -1);
  for (size_t i = n, j = m; i && j;) {
    if (cost(i - 1, j - 1) < 1e8 && std::fabs(at(i, j) - at(i - 1, j - 1) - cost(i - 1, j - 1)) < 1e-9) { to[i - 1] = (int)j - 1; from[j - 1] = (int)i - 1; --i; --j; }
    else if (std::fabs(at(i, j) - at(i - 1, j) - kAlone) < 1e-9) --i;
    else --j;
  }
  for (size_t i = 0; i < n; ++i) {  // moved to another place
    if (to[i] >= 0) continue;
    int best = -1;
    double c = 1e8;
    for (size_t j = 0; j < m; ++j) if (from[j] < 0 && cost(i, j) < c) { c = cost(i, j); best = (int)j; }
    if (best >= 0) { to[i] = best; from[(size_t)best] = (int)i; }
  }
  std::vector<Match> r;
  for (size_t i = 0; i < n; ++i) r.push_back({(int)i, to[i], 0});
  for (size_t j = 0; j < m; ++j) if (from[j] < 0) r.push_back({-1, (int)j, 0});
  return r;
}

double moved(double s, const std::vector<Shot>& was, const std::vector<Shot>& now, const std::vector<Match>& m) {
  for (const Match& q : m) {
    if (q.from < 0) continue;
    const Shot& a = was[(size_t)q.from];
    if (s < a.a - 1e-6 || (s >= a.b - 1e-6 && (size_t)q.from + 1 < was.size())) continue;
    if (q.to < 0) return -1;
    const Shot& b = now[(size_t)q.to];
    const double in = s - a.a - q.skip;
    return in < -1e-6 || in > b.b - b.a + 1e-6 ? -1 : std::clamp(b.a + in, b.a, b.b);
  }
  return -1;
}

}  // namespace fn::video
