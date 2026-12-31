// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the CPU of every device (mixer/device_load.h): twice a second the Mixer's reading goes to the devices that are in
// sight and to the plug-ins' windows, and to the open card of a right-click. Nothing at all while none of them shows.
#include <algorithm>
#include <string>

#include "core/app_core.h"
#include "cmds/track_menu.h"
#include "devices/load_meter.h"
#include "devices/song_link.h"
#include "mixer/mixer.h"

namespace fn {
namespace {
fm::Value deviceIn(const fm::Value& track, const std::string& id) {
  if (id == "inst") return track.get("inst");
  const fm::Value fx = track.get("fx");
  for (size_t i = 0; i < fx.size(); ++i) if (fx.at(i).get("id").str() == id) return fx.at(i);
  return {};
}
bool isOn(const fm::Value& d) { const fm::Value on = d.get("on"); return !(on.isBool() && !on.boolean()); }
std::string plugKeyOf(const fm::Value& d) { const fm::Value p = dev::songPlug(d); return p.isObj() ? std::string(p.get("key").str()) : std::string(); }
std::string nameOf(const fm::Value& d, bool inst) {
  if (const fm::Value p = dev::songPlug(d); p.isObj()) return std::string(p.get("name").str());
  const std::string type = dev::deviceType(d);
  const dev::DeviceDef* def = dev::Catalog::get().find(type, inst);
  return def && !def->name.empty() ? def->name : type;
}
// where a plug-in stands in the song
bool plugAt(const fm::Value& tracks, const std::string& key, std::string* track, std::string* id) {
  for (size_t i = 0; i < tracks.size(); ++i) {
    const fm::Value t = tracks.at(i);
    if (t.get("inst").isObj() && plugKeyOf(t.get("inst")) == key) { *track = t.get("id").str(); *id = "inst"; return true; }
    const fm::Value fx = t.get("fx");
    for (size_t k = 0; k < fx.size(); ++k)
      if (plugKeyOf(fx.at(k)) == key) { *track = t.get("id").str(); *id = fx.at(k).get("id").str(); return true; }
  }
  return false;
}
}  // namespace

void AppCore::wireLoads() {
  fDevices->openLoad = [this](const std::string& track, const std::string& id, SkRect from) { openLoadCard(track, id, from); };
  fDevices->touched = [this](const std::string& track, const std::string& id) { fLoads.changed(track, id, fUi.now()); };
}

void AppCore::wirePlugLoads() {
  fPlug->loadOf = [this](const std::string& key) {
    std::string t, id;
    if (!fArr->song() || !plugAt(dev::tracksAndMaster(fArr->song()->shown()), key, &t, &id)) return ui::DeviceLoad();
    return loadOf(t, id);
  };
  fPlug->loadTrace = [this](const std::string& key) -> const ui::LoadBook::Trace* {
    std::string t, id;
    return fArr->song() && plugAt(dev::tracksAndMaster(fArr->song()->shown()), key, &t, &id) ? fLoads.trace(t, id) : nullptr;
  };
  fPlug->openLoad = [this](const std::string& key, SkRect from) {
    std::string t, id;
    if (fArr->song() && plugAt(dev::tracksAndMaster(fArr->song()->shown()), key, &t, &id)) openLoadCard(t, id, from);
  };
  fPlug->turnedIn = [this](const std::string& key) {
    std::string t, id;
    if (fArr->song() && plugAt(dev::tracksAndMaster(fArr->song()->shown()), key, &t, &id)) fLoads.changed(t, id, fUi.now());
  };
}

ui::DeviceLoad AppCore::loadOf(const std::string& track, const std::string& id) const {
  const song::Song* s = fArr->song();
  if (!s) return {};
  const fm::Value T = dev::tracksAndMaster(s->shown());
  for (size_t i = 0; i < T.size(); ++i)
    if (T.at(i).get("id").str() == track) {
      const fm::Value d = deviceIn(T.at(i), id);
      const std::string key = d.isObj() ? plugKeyOf(d) : std::string();
      return fLoads.of(track, id, isOn(d), !key.empty() && fPlug && (fPlug->down(key).state == dev::PlugDown::Off || fPlugDown.count(key)));
    }
  return {};
}

void AppCore::feedLoads() {
  std::vector<plug::EditorFrame*> wins;
  for (ui::View* l : fUi.layers()) if (l->describe().compare(0, 7, "editor ") == 0) wins.push_back(static_cast<plug::EditorFrame*>(l));
  if (fDevices->levelsOf().empty() && wins.empty()) return;
  const double now = fUi.now();
  if (fLoadSong != fArr->song()) { fLoadSong = fArr->song(); fLoads.clear(); }  // (another song uses the same ids)
  ui::Impact& im = fArr->mixer()->impact;
  im.step(now);
  song::Engine& e = fArr->engine();
  bool news = fLoads.take(im, now, e.blockMs());
  news |= fLoads.settle(now, fArr->playing() ? 1.7 : 0.7);  // (after Stop the levels fall for about a second: no frame of its own)
  size_t sight = fDevices->loadsKey();  // other devices came into sight, or one was switched on or off
  for (plug::EditorFrame* f : wins) sight = sight * 31 + (size_t)f;
  if (!news && sight == fLoadSight) return;
  fLoadSight = sight;
  fDevices->setLoads([this](const std::string& t, const std::string& id) { return loadOf(t, id); });
  for (plug::EditorFrame* f : wins) f->loadsIn();
  if (fLoadCard && fUi.hasLayer(fLoadCard)) fLoadCard->sync(); else fLoadCard = nullptr;
}

void AppCore::switchDevice(const std::string& track, const std::string& id, bool on) {
  song::Song* s = fArr->song();
  if (!s) return;
  const int t = s->trackIndex(track);
  const fm::Value T = dev::tracksAndMaster(s->value());
  const fm::Value v = T.at(t < 0 ? T.size() - 1 : (size_t)t);
  if (id == "inst") {
    if (t >= 0) s->setInstOn(t, on);
    return;
  }
  const fm::Value fx = v.get("fx");
  for (size_t i = 0; i < fx.size(); ++i) if (fx.at(i).get("id").str() == id) { s->setFxOn(t, (int)i, on); return; }
}

void AppCore::openLoadCard(const std::string& track, const std::string& id, SkRect from) {
  song::Song* s = fArr->song();
  if (!s) return;
  const int ti = s->trackIndex(track);  // -1: the Master
  auto value = [this, track, id] {
    if (song::Song* q = fArr->song()) {
      const fm::Value T = dev::tracksAndMaster(q->shown());
      for (size_t i = 0; i < T.size(); ++i) if (T.at(i).get("id").str() == track) return deviceIn(T.at(i), id);
    }
    return fm::Value();
  };
  const fm::Value d = value();
  if (!d.isObj()) return;
  dev::LoadCard::Host h;
  h.name = nameOf(d, id == "inst");
  h.load = [this, track, id] { return loadOf(track, id); };
  h.trace = [this, track, id] { return fLoads.trace(track, id); };
  h.since = [this, track, id](double* p) { return fLoads.since(track, id, fUi.now(), p); };
  h.delay = [this, track, id]() -> std::string {
    int at = -1;
    if (id != "inst")
      if (song::Song* q = fArr->song()) {
        const fm::Value T = dev::tracksAndMaster(q->shown());
        for (size_t i = 0; i < T.size(); ++i)
          if (T.at(i).get("id").str() == track) {
            const fm::Value fx = T.at(i).get("fx");
            for (size_t k = 0; k < fx.size(); ++k) if (fx.at(k).get("id").str() == id) at = (int)k;
          }
      }
    if (id != "inst" && at < 0) return "\u2013";
    fArr->engine().askLatencies();
    const std::string t = fArr->engine().delayOf(track, at);  // "3.0 ms (144 samples)"
    const size_t m = t.find(" ms");
    if (m == std::string::npos) return t.empty() ? "\u2013" : "0 ms";
    const size_t from2 = t.find_last_not_of("0123456789.", m - 1);
    return t.substr(from2 == std::string::npos ? 0 : from2 + 1, m + 3 - (from2 == std::string::npos ? 0 : from2 + 1));
  };
  h.heaviest = [this, track, id] {
    std::vector<dev::LoadCard::Heavy> out;
    song::Song* q = fArr->song();
    if (!q) return out;
    const fm::Value T = dev::tracksAndMaster(q->shown());
    for (const ui::LoadBook::Row& r : fLoads.heaviest(4))
      for (size_t i = 0; i < T.size(); ++i) {
        if (T.at(i).get("id").str() != r.track) continue;
        const fm::Value v = deviceIn(T.at(i), r.id);
        if (!v.isObj()) break;
        out.push_back({nameOf(v, r.id == "inst"), std::string(T.at(i).get("name").str()), r.pct, r.track == track && r.id == id, [this, to = r] {
                         song::Song* z = fArr->song();
                         if (!z) return;
                         const int t = z->trackIndex(to.track);
                         if (t < 0) fArr->mixer()->selectOnly(-1);  // the Master's effects show in the dock
                         else if (fArr->mixer()->goDevice) fArr->mixer()->goDevice(t, to.id == "inst" ? "" : to.id);
                       }});
        break;
      }
    return out;
  };
  h.fixes = [this, track, id, value, ti] {
    using Fix = dev::LoadCard::Host::Fix;
    std::vector<Fix> f;
    song::Song* q = fArr->song();
    const fm::Value v = value();
    if (!q || !v.isObj()) return f;
    const ui::DeviceLoad l = loadOf(track, id);
    if (l.state == ui::DeviceLoad::Stopped && fPlug) f.push_back({"again", "Load Again", "Loads plug-in again", [this] { fPlug->again(); }});
    const int t = q->trackIndex(track);
    if (ti >= 0 && t >= 0 && !q->tracks[(size_t)t].frozen && !q->tracks[(size_t)t].group && !q->tracks[(size_t)t].bus && l.state != ui::DeviceLoad::Off) {
      if (id == "inst") f.push_back({"freeze", "Freeze Instrument", "Records it once, effects stay live. It then needs almost nothing",
                                     [this, track] { if (const int n = fArr->song()->trackIndex(track); n >= 0) cmds::freezeTracks(*this, {n}, song::Song::Render::Pre); }});
      else f.push_back({"freeze", "Freeze Up to Here", "Records track up to this device. Later effects stay live",
                        [this, track, id] { if (const int n = fArr->song()->trackIndex(track); n >= 0) cmds::freezeUpTo(*this, n, id); }});
    }
    const bool on = isOn(v);
    f.push_back({"power", on ? "Switch Off" : "Switch On", on ? "Off, it needs nothing" : "Hear it again", [this, track, id, on] { switchDevice(track, id, !on); }});
    const int now = fArr->engine().blockFrames();
    if (const int next = now > 0 ? std::max(256, now * 2) : 0; next && next <= 4096)
      f.push_back({"buffer", "Bigger Buffer", "Sound card takes " + std::to_string(next) + " samples at once: steadier, a little later",
                   [this, next] {
                     int to = 256;
                     while (to < next) to *= 2;
                     fFrame->prefs.set("audio.buffer", frame::Json(std::to_string(std::min(to, 4096))));
                     fUi.notify("Buffer is " + std::to_string(std::min(to, 4096)) + " samples now", 1);
                   }});
    return f;
  };
  fLoadCard = dev::LoadCard::open(fUi, std::move(h), from);
}

}  // namespace fn
