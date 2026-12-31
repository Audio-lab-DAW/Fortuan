// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the Limiter's picture knows of the song (limiter_song.h).
#include "devices/limiter_song.h"

#include <algorithm>

#include "json.h"
#include "song/limiter_sections.h"

namespace fn::dev::lims {
using fm::Value;

std::map<std::string, Song>& all() { static std::map<std::string, Song> m; return m; }
Song& of(const std::string& fx) { return all()[fx]; }
Look& look() { static Look l; return l; }
std::function<void(const std::string&, const char*, const std::string&, double)> act;
std::function<double(double)> placeOf;

std::string chosen(const Value& fx) {
  if (!song::limiterSectionsOn(fx)) return "";
  const auto i = all().find(std::string(fx.get("id").str()));
  return i != all().end() && i->second.chosen() ? i->second.sel : "";
}
bool ownKey(const std::string& key) { const auto& k = song::limiterSectionKeys(); return key == "alg" || std::count(k.begin(), k.end(), key); }

Value overlay(const Value& fx) {
  const std::string id = chosen(fx);
  if (id.empty()) return fx;
  Value p = fx.get("p");
  const Value own = song::limiterSection(fx, id).get("p");
  for (uint32_t i = 0; own.isObj() && i < own.obj()->size(); ++i) p = fm::objWith(p, own.obj()->keyAt(i), own.obj()->valAt(i));
  if (const Value a = fx.get("p").get("alg"); song::limiterWholeOnly(std::string(a.str()))) p = fm::objWith(p, fm::key("alg"), a);
  return fm::objWith(fx, fm::key("p"), p);
}

Value apart(const Value& old, const Value& now) {
  const std::string id = chosen(old);
  if (id.empty()) return now;
  const Value was = overlay(old).get("p"), all = old.get("p"), to = now.get("p");
  Value p = to, s = old.get("sec"), by = s.get("by").isObj() ? s.get("by") : fm::emptyObj(), mine = by.get(id).isObj() ? by.get(id) : fm::emptyObj();
  Value own = mine.get("p").isObj() ? mine.get("p") : fm::emptyObj();
  auto one = [&](const std::string& k) {
    const fm::KeyId K = fm::key(k);
    if (fm::json::toText(to.get(k)) != fm::json::toText(was.get(k))) own = to.get(k).isNull() ? fm::objWithout(own, K) : fm::objWith(own, K, to.get(k));
    p = all.get(k).isNull() ? fm::objWithout(p, K) : fm::objWith(p, K, all.get(k));  // the song's own stays as it is
  };
  one("alg");
  for (const std::string& k : song::limiterSectionKeys()) one(k);
  const std::string alg(to.get("alg").str()), before(was.get("alg").str());
  if (alg != before) {  // an algorithm by others is the whole song's, and so is leaving it
    if (song::limiterWholeOnly(alg)) { p = fm::objWith(p, fm::key("alg"), to.get("alg")); own = fm::objWithout(own, fm::key("alg")); }
    else if (song::limiterWholeOnly(before)) p = fm::objWith(p, fm::key("alg"), Value::str("own"));
  }
  by = fm::objWith(by, fm::key(id), fm::objWith(mine, fm::key("p"), own));
  return fm::objWith(fm::objWith(now, fm::key("p"), p), fm::key("sec"), fm::objWith(s, fm::key("by"), by));
}

}  // namespace fn::dev::lims
