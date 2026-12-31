// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see warp_how.h.
#include "song/warp_how.h"

#include <algorithm>
#include <cmath>

#include "json.h"
#include "song/song.h"

namespace fn::song {
using fm::Value;
namespace {
double num(const Value& v, double d) { return v.isNum() && std::isfinite(v.num()) ? v.num() : d; }
std::vector<double> list(const Value& v) {
  std::vector<double> r;
  for (size_t i = 0; i < v.size(); ++i) if (v.at(i).isNum()) r.push_back(v.at(i).num());
  std::sort(r.begin(), r.end());
  return r;
}
Value put(const Value& o, const char* k, const Value& v) { return v.isNull() ? (o.find(k) ? fm::objWithout(o, fm::key(k)) : o) : fm::objWith(o, fm::key(k), v); }
std::string text(double v) { std::string s; fm::json::writeNumber(s, std::round(v * 1e5) / 1e5); return s; }
std::string text(const std::vector<double>& l) { std::string s; for (double v : l) s += (s.empty() ? "" : ",") + text(v); return s; }
}  // namespace

WarpHow warpHow(const Value& W) {
  WarpHow h;
  if (!W.isObj()) return h;
  if (const Value g = W.get("gap"); g.isStr()) h.gap = std::string(g.str());
  h.env = std::clamp(num(W.get("env"), 100), 0.0, 100.0);
  h.grain = std::clamp(num(W.get("gz"), 60), 10.0, 400.0);
  h.flux = std::clamp(num(W.get("fl"), .25), 0.0, 1.0);
  h.tones = std::clamp(num(W.get("tn"), 1), .25, 4.0);
  h.tight = std::clamp(num(W.get("ti"), 0), 0.0, 1.0);
  h.add = list(W.get("ha"));
  h.cut = list(W.get("hc"));
  return h;
}

Value withHow(Value W, const WarpHow& h) {
  if (!W.isObj()) W = fm::emptyObj();
  const WarpHow d;
  auto n = [&](const char* k, double v, double def) { W = put(W, k, std::fabs(v - def) < 1e-9 ? Value() : Value::num(std::round(v * 1e4) / 1e4)); };
  auto l = [&](const char* k, const std::vector<double>& v) {
    std::vector<Value> a;
    for (double x : v) a.push_back(Value::num(std::round(x * 1e5) / 1e5));
    W = put(W, k, a.empty() ? Value() : fm::makeArr(std::move(a)));
  };
  W = put(W, "gap", h.gap.empty() ? Value() : Value::str(h.gap));
  n("env", h.env, d.env); n("gz", h.grain, d.grain); n("fl", h.flux, d.flux); n("tn", h.tones, d.tones); n("ti", h.tight, d.tight);
  l("ha", h.add); l("hc", h.cut);
  return W;
}

std::string howJob(const WarpHow& h) {
  const WarpHow d;
  std::string s;
  auto n = [&](const char* k, double v, double def) { if (v != def) s += std::string(",\"") + k + "\":" + text(v); };
  if (!h.gap.empty()) s += ",\"gap\":" + fm::json::toText(Value::str(h.gap));
  n("env", h.env, d.env); n("grain", h.grain, d.grain); n("flux", h.flux, d.flux); n("tones", h.tones, d.tones); n("tight", h.tight, d.tight);
  if (!h.add.empty()) s += ",\"ha\":\"" + text(h.add) + "\"";
  if (!h.cut.empty()) s += ",\"hc\":\"" + text(h.cut) + "\"";
  return s;
}

std::vector<std::string> pieceKinds(const std::vector<WarpPt>& w) {
  std::vector<std::string> k;
  std::string now;
  for (size_t i = 0; i + 1 < w.size(); ++i) {
    if (!w[i].k.empty()) now = w[i].k == "=" ? std::string() : w[i].k;
    k.push_back(now);
  }
  return k;
}

namespace {
void keepKinds(std::vector<WarpPt>& w, const std::vector<std::string>& k) {  // one kind a piece -> only where it changes
  std::string now;
  for (size_t i = 0; i < w.size(); ++i) {
    const std::string q = i < k.size() ? k[i] : now;
    w[i].k = q == now ? std::string() : q.empty() ? std::string("=") : q;
    now = q;
  }
}
}  // namespace

void setPieceKind(std::vector<WarpPt>& w, size_t piece, const std::string& kind) {
  std::vector<std::string> k = pieceKinds(w);
  if (piece >= k.size()) return;
  k[piece] = kind == "=" ? std::string() : kind;
  keepKinds(w, k);
}

void carryKinds(const std::vector<WarpPt>& from, std::vector<WarpPt>& to, double shift) {
  const std::vector<std::string> F = pieceKinds(from);
  std::vector<std::string> k;
  for (size_t i = 0; i + 1 < to.size() && !F.empty(); ++i) {
    const double mid = (to[i].s + to[i + 1].s) / 2 + shift;
    size_t p = 0;
    while (p + 1 < F.size() && from[p + 1].s <= mid) ++p;
    k.push_back(F[p]);
  }
  keepKinds(to, k);
}
WarpHow shifted(WarpHow h, double by) {
  for (auto* l : {&h.add, &h.cut}) {
    for (double& x : *l) x -= by;
    l->erase(std::remove_if(l->begin(), l->end(), [](double x) { return x < 0; }), l->end());
  }
  return h;
}

void eraseMarker(std::vector<WarpPt>& w, size_t i) {
  if (i >= w.size()) return;
  std::vector<std::string> k = pieceKinds(w);
  if (i < k.size()) k.erase(k.begin() + (long)i);
  w.erase(w.begin() + (long)i);
  keepKinds(w, k);
}

std::vector<std::pair<double, std::string>> kindsBySecond(const std::vector<WarpPt>& w) {
  std::vector<std::pair<double, std::string>> r;
  for (size_t i = 0; i + 1 < w.size(); ++i) if (!w[i].k.empty()) r.push_back({w[i].s, w[i].k == "=" ? std::string() : w[i].k});
  return r;
}

const char* kindName(const std::string& k) {
  return k == "beats" ? "Drums" : k == "cx" ? "Full Mix" : k == "ton" ? "Solo" : k == "tex" ? "Texture" : k == "pitch" ? "Tape" : k == "auto" ? "Auto" : "Smooth";
}

PitchLine pitchLine(const Value& cd) {
  PitchLine l;
  const Value p = cd.get("pl");
  for (size_t i = 0; i < p.size(); ++i) l.push_back({num(p.at(i).get("x"), 0), std::clamp(num(p.at(i).get("v"), 0), -48.0, 48.0)});
  std::stable_sort(l.begin(), l.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  return l;
}
Value pitchLineValue(PitchLine l) {
  std::stable_sort(l.begin(), l.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  if (l.empty()) return Value();
  std::vector<Value> a;
  for (const auto& [x, v] : l) {
    fm::ObjBuilder o;
    o.set(fm::key("x"), Value::num(std::round(x * 1e5) / 1e5));
    o.set(fm::key("v"), Value::num(std::round(std::clamp(v, -48.0, 48.0) * 100) / 100));
    a.push_back(o.build());
  }
  return fm::makeArr(std::move(a));
}
double pitchAt(const PitchLine& l, double x) {
  if (l.empty()) return 0;
  if (x < l.front().first) return l.front().second;
  for (size_t i = 1; i < l.size(); ++i)
    if (x < l[i].first) return l[i - 1].second + (l[i].second - l[i - 1].second) * (x - l[i - 1].first) / std::max(1e-9, l[i].first - l[i - 1].first);
  return l.back().second;
}
}  // namespace fn::song
