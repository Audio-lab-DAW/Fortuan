// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: which plug-ins and devices the people of a shared song have (together.h): who hears a finished sound instead,
// and "Shared only": the Browser and the menus show only what everybody has.
#include <algorithm>

#include "../../model/json.h"
#include "arrange/arrange.h"
#include "core/app_core.h"
#include "devices/catalog.h"
#include "devices/song_link.h"
#include "plugins/plugins.h"
#include "scene.h"
#include "together/together.h"

namespace fn::together {
using fm::Value;
namespace {
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
std::string plugKey(const std::string& path, const std::string& uid) { return plug::formatOf(path) + ":" + uid; }
const std::string kUnknown = "?";  // no plug-in scan there yet
bool hasPlug(const std::set<std::string>& h, const std::string& key) { return h.count(key) || h.count(kUnknown); }
}  // namespace

Value Together::have() const {
  std::vector<Value> plugs, devices;
  const bool known = fA.fPlug && fA.fPlug->list().when;  // before the first scan nobody knows: then nothing is said
  if (known) for (auto& f : fA.fPlug->list().plugins) if (!f.uid.empty()) plugs.push_back(Value::str(plugKey(f.path, f.uid)));
  for (auto* L : {&dev::Catalog::get().effects(), &dev::Catalog::get().instruments()}) for (auto& d : *L) devices.push_back(Value::str(d.type));
  fm::ObjBuilder o;
  if (known) o.set(fm::key("plugs"), fm::makeArr(std::move(plugs)));
  o.set(fm::key("devices"), fm::makeArr(std::move(devices)));
  return o.build();
}

// by name: somebody's two computers count as one. Who said nothing (another program, an old file) is left out
std::map<std::string, std::set<std::string>> Together::theyHave() const {
  std::map<std::string, std::set<std::string>> r;
  if (fT)
    for (auto& [id, p] : fT->s.people) {
      if (fT->s.isMe(id) || !p.have.get("devices").size()) continue;
      auto& h = r[p.name];
      if (!p.have.get("plugs").isArr()) h.insert(kUnknown);
      for (const char* k : {"plugs", "devices"}) for (size_t i = 0; i < p.have.get(k).size(); ++i) h.insert(text(p.have.get(k).at(i)));
    }
  return r;
}

std::string Together::lacking(const std::string& part) const {
  const int ti = fSong ? fSong->trackIndex(part) : -1;
  if (ti < 0 || fSong->tracks[(size_t)ti].frozen) return "";
  struct Use { std::string key, name; bool plug; };
  std::vector<Use> uses;
  auto add = [&](const Value& d, bool inst) {
    if (!d.isObj() || (d.get("on").isBool() && !d.get("on").boolean())) return;
    if (const Value p = dev::songPlug(d); p.isObj()) {
      if (!text(p.get("uid")).empty()) uses.push_back({plugKey(text(p.get("path")), text(p.get("uid"))), text(p.get("name")), true});
      return;
    }
    const std::string type = dev::deviceType(d);
    const dev::DeviceDef* def = dev::Catalog::get().find(type, inst);
    if (!type.empty()) uses.push_back({type, def ? def->name : type, false});
  };
  const Value t = fSong->trackValue(ti), F = t.get("fx");
  add(t.get("inst"), true);
  if (!fm::scene::truthy(t.get("fxByp"))) for (size_t i = 0; i < F.size(); ++i) add(F.at(i), false);
  if (uses.empty()) return "";
  std::string s;
  int more = -1;
  for (auto& [who, h] : fTheirs) {
    std::string what;
    for (auto& u : uses) if (u.plug ? !hasPlug(h, u.key) : !h.count(u.key)) { what = u.name; break; }
    if (what.empty()) continue;
    if (++more == 0) s = who + " lacks " + what;
  }
  return more > 0 ? s + " and " + std::to_string(more) + " more" : s;
}

bool Together::sharedOnly() const { return fT && fT->shared; }
void Together::setSharedOnly(bool on) {
  if (!fT || fT->shared == on) return;
  fT->shared = on;
  store();
  share();
  changed();
}

// the filter of the song on screen; it is set again only when it is another one
void Together::share() {
  fTheirs = theyHave();
  using Lists = std::map<std::string, std::set<std::string>>;
  const std::shared_ptr<Lists> all = sharedOnly() && !fTheirs.empty() ? std::make_shared<Lists>(fTheirs) : nullptr;
  if (all ? fShared && *all == *fShared : !fShared) return;
  fShared = all;
  if (!all) return dev::Catalog::setShared(nullptr);
  dev::Catalog::setShared([all](const dev::DeviceDef& d) {
    const std::string key = d.plug() ? plugKey(d.path, d.uid) : d.type;
    return std::all_of(all->begin(), all->end(), [&](auto& p) { return d.plug() ? hasPlug(p.second, key) : p.second.count(key) > 0; });
  });
}

void Together::plugsChanged() {
  if (!fT) return;
  stand();
  changed();
}

}  // namespace fn::together
