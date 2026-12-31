// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Limiter with settings of its own for each section of the song (limiter_sections.h).
#include "song/limiter_sections.h"

#include <algorithm>
#include <set>

#include "devices/catalog.h"
#include "devices/song_link.h"
#include "edits.h"
#include "json.h"
#include "scene.h"
#include "song/knobs.h"
#include "song/song.h"

namespace fn::song {
using fm::Value;

namespace {
fm::KeyId K(const char* k) { return fm::key(k); }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : ""; }
double num(const Value& v, double d) { return v.isNum() ? v.num() : d; }
double number(const Value& p, const std::string& k) {
  const dev::DeviceDef* d = dev::Catalog::get().fx("mlim");
  const dev::ParamDef* q = d ? d->param(k) : nullptr;
  return num(p.get(k), q ? q->def : 0);
}
}  // namespace

const std::vector<std::string>& limiterSectionKeys() {
  static const std::vector<std::string> k{"gain", "sty", "smo", "snp", "wrm", "bdy"};
  return k;
}
bool limiterSectionsOn(const Value& fx) { return text(fx.get("type")) == "mlim" && fm::scene::truthy(fx.get("sec").get("on")); }
Value limiterSection(const Value& fx, const std::string& id) { return id.empty() ? Value() : fx.get("sec").get("by").get(id); }
Value limiterSectionDials(const Value& fx, const std::string& id) {
  Value p = fx.get("p").isObj() ? fx.get("p") : fm::emptyObj();
  const Value s = limiterSection(fx, id);
  if (fm::scene::truthy(s.get("off")) && limiterWholeOnly(text(p.get("alg")))) return fm::objWith(p, K("gain"), Value::num(0));
  if (fm::scene::truthy(s.get("off"))) return fm::objWith(fm::objWith(fm::objWith(p, K("gain"), Value::num(0)), K("alg"), Value::str("own")), K("sty"), Value::num(0));
  const Value own = s.get("p");
  for (uint32_t i = 0; own.isObj() && i < own.obj()->size(); ++i) p = fm::objWith(p, own.obj()->keyAt(i), own.obj()->valAt(i));
  if (const Value a = fx.get("p").get("alg"); limiterWholeOnly(text(a)) || limiterWholeOnly(text(p.get("alg")))) p = a.isNull() ? fm::objWithout(p, K("alg")) : fm::objWith(p, K("alg"), a);
  return p;
}
bool limiterWholeOnly(const std::string& alg) { return fm::scene::Builder::limiterCharacter(alg) < 0; }

namespace {
// `track`'s effect `id` with f applied to it, as the whole list; null = no such effect
Value changed(const Value& list, const std::string& id, const std::function<Value(Value)>& f) {
  std::vector<Value> xs;
  bool any = false;
  for (size_t i = 0; i < list.size(); ++i) {
    const Value x = list.at(i);
    const bool it = text(x.get("id")) == id && text(x.get("type")) == "mlim";
    xs.push_back(it ? f(x) : x);
    any = any || !xs.back().sameNode(x);
  }
  return any ? fm::makeArr(std::move(xs)) : Value();
}
Value withBy(const Value& fx, const std::string& section, const Value& v) {
  Value s = fx.get("sec").isObj() ? fx.get("sec") : fm::emptyObj(), by = s.get("by").isObj() ? s.get("by") : fm::emptyObj();
  by = v.isObj() && v.obj()->size() ? fm::objWith(by, fm::key(section), v) : fm::objWithout(by, fm::key(section));
  return fm::objWith(fx, K("sec"), fm::objWith(s, K("by"), by));
}
}  // namespace

bool Song::editLimiter(const char* label, int track, const std::string& id, bool live, const std::function<Value(Value)>& f) {
  if (track >= (int)tracks.size()) return false;
  const Value to = changed(track < 0 ? value().get("mfx") : shown().get("tracks").at((size_t)track).get("fx"), id, f);
  if (!to.isArr()) return false;
  fm::Tx t = tx(label, live);
  putMix(t, track, track < 0 ? "mfx" : "fx", to);
  return done(t, live);
}
bool Song::setLimiterSections(int track, const std::string& id, bool on) {
  if (on) nameParts();  // the settings go by the sections' ids
  return editLimiter(on ? "Limiter per section" : "Limiter for whole song", track, id, false, [&](Value f) {
    return limiterSectionsOn(f) == on ? f : fm::objWith(f, K("sec"), fm::objWith(f.get("sec").isObj() ? f.get("sec") : fm::emptyObj(), K("on"), Value::boolean(on)));
  });
}
bool Song::setLimiterSection(int track, const std::string& id, const std::string& section, const std::string& key, Value v, bool live) {
  if (section.empty() || (key != "alg" && !std::count(limiterSectionKeys().begin(), limiterSectionKeys().end(), key))) return false;
  return editLimiter("Limiter for a section", track, id, live, [&](Value f) {
    Value s = limiterSection(f, section).isObj() ? limiterSection(f, section) : fm::emptyObj(), p = s.get("p").isObj() ? s.get("p") : fm::emptyObj();
    return withBy(f, section, fm::objWith(s, K("p"), v.isNull() ? fm::objWithout(p, fm::key(key)) : fm::objWith(p, fm::key(key), v)));
  });
}
bool Song::setLimiterSectionOff(int track, const std::string& id, const std::string& section, bool off) {
  if (section.empty()) return false;
  return editLimiter(off ? "Limiter off in a section" : "Limiter on in a section", track, id, false, [&](Value f) {
    const Value s = limiterSection(f, section).isObj() ? limiterSection(f, section) : fm::emptyObj();
    if (fm::scene::truthy(s.get("off")) == off) return f;
    return withBy(f, section, off ? fm::objWith(s, K("off"), Value::boolean(true)) : fm::objWithout(s, K("off")));
  });
}
bool Song::copyLimiterSection(int track, const std::string& id, const std::string& from, const std::vector<std::string>& to) {
  return editLimiter("Copy limiter settings", track, id, false, [&](Value f) {
    const Value v = limiterSection(f, from);
    for (const std::string& s : to) if (s != from && !s.empty()) f = withBy(f, s, v);
    return f;
  });
}

// ---------------------------------------------------------------------------------------------------- the engine's list

// where the settings change: from each beat on the section that counts there ("" = none)
std::vector<std::pair<double, std::string>> Song::sectionSpans() const {
  std::set<double> cuts{0};
  for (const Section& s : sections) {
    cuts.insert(std::max(0.0, s.start));
    cuts.insert(std::max(0.0, s.start + s.len));
  }
  std::vector<std::pair<double, std::string>> o;
  for (double b : cuts) {
    const int i = sectionAt(b);
    const std::string id = i < 0 ? "" : sections[(size_t)i].id;
    if (o.empty() || o.back().second != id) o.push_back({b, id});
  }
  return o;
}

void Song::limiterList(const AutoArgs& a, std::vector<std::string>& listed, std::string& o) const {
  if (liveOn || playOnly || !a.sections) return;
  const Value T = dev::tracksAndMaster(value());
  std::vector<std::pair<double, std::string>> spans;
  for (size_t t = 0; t < T.size(); ++t) {
    const Value F = T.at(t).get("fx");
    const std::string tid = text(T.at(t).get("id"));
    if (!a.only.empty() && t < tracks.size() && !tracks[t].bus && !std::count(a.only.begin(), a.only.end(), tid)) continue;
    for (size_t j = 0; j < F.size(); ++j) {
      const Value f = F.at(j);
      const int at = limiterSectionsOn(f) ? dev::sceneFxIndex(F, (int)j, fm::scene::truthy(T.at(t).get("fxByp"))) : -1;
      if (at < 0) continue;
      if (spans.empty()) spans = sectionSpans();
      std::vector<Value> p;
      for (const auto& [b, id] : spans) p.push_back(limiterSectionDials(f, id));
      auto add = [&](const std::string& key, const std::vector<double>& v) {
        if (std::all_of(v.begin(), v.end(), [&](double x) { return x == v[0]; }) && v[0] == (key == "chr" ? fm::scene::Builder::limiterCharacter(f.get("p").get("alg").str()) : number(f.get("p"), key))) return;
        const std::string pid = "f:" + tid + ":" + text(f.get("id")) + ":" + key;
        if (std::count(listed.begin(), listed.end(), pid) || (!a.held.empty() && a.held == pid) || a.along.count(pid)) return;
        double lo = v[0], hi = v[0];
        for (double x : v) { lo = std::min(lo, x); hi = std::max(hi, x); }
        if (hi == lo) hi = lo + 1;
        if (o.size() > 1) o += ',';
        o += "{\"n\":" + fm::json::toText(Value::str(tid)) + ",\"k\":\"fx\",\"i\":" + std::to_string(at) + ",\"key\":\"" + key + "\",\"pts\":[";
        auto dot = [&](double b, double x) {
          if (o.back() != '[') o += ',';
          fm::json::writeNumber(o, b); o += ',';
          fm::json::writeNumber(o, (x - lo) / (hi - lo)); o += ",0";
        };
        dot(spans[0].first, v[0]);
        for (size_t i = 1; i < v.size(); ++i) if (v[i] != v[i - 1]) { dot(spans[i].first - 1e-6, v[i - 1]); dot(spans[i].first, v[i]); }  // it is there on the first beat; the device itself glides
        o += "],\"map\":[";
        fm::json::writeNumber(o, lo); o += ',';
        fm::json::writeNumber(o, hi); o += "]}";
        if (a.pids) a.pids->push_back(pid);
        listed.push_back(pid);
      };
      std::vector<double> c;
      for (const Value& q : p) c.push_back(fm::scene::Builder::limiterCharacter(q.get("alg").str()));
      if (fm::scene::Builder::limiterCharacter(f.get("p").get("alg").str()) >= 0 && std::none_of(c.begin(), c.end(), [](double x) { return x < 0; })) add("chr", c);
      for (const std::string& key : limiterSectionKeys()) {
        std::vector<double> v;
        for (const Value& q : p) v.push_back(number(q, key));
        add(key, v);
      }
    }
  }
}

}  // namespace fn::song
