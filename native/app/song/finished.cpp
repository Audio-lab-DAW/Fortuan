// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a track that plays its finished sound in place of its devices (docs/native-ui/together.md, section 6): a plug-in
// or a device of it is not on this computer, or somebody chose it to save power, or an offer is listened to (together/).
//  - Only the scene the engine gets is another one: the track's node plays one sound file, from the song's start. The song itself
//    knows nothing of it, so it is never saved, sent, undone or bounced in place of the real track.
//  - The sound is from before the fader (Exporter, preFader): volume, pan, sends, group, Width and the Stage go on working on it.
//  - An effect that is left out keeps its place in the list as a type no engine knows, so every other one is found where it was.
#include "devices/catalog.h"
#include "devices/song_link.h"
#include "json.h"
#include "scene.h"
#include "song/song.h"

namespace fn::song {
using fm::Value;
namespace {
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }

Value clipOf(const Finished& f, double beats, double bpm) {
  fm::ObjBuilder c;
  c.set(fm::key("file"), Value::str(f.wav));
  c.set(fm::key("id"), Value::str("finished"));
  c.set(fm::key("src"), Value::str("finished"));
  c.set(fm::key("at"), Value::num(0));
  c.set(fm::key("off"), Value::num(0));
  c.set(fm::key("dur"), Value::num(beats * 60 / bpm));  // (lengths in seconds at the first tempo, song/tempo.cpp)
  c.set(fm::key("gain"), Value::num(1));
  return c.build();
}
Value plays(Value n, const Finished& f, double beats, double bpm) {
  std::vector<Value> fx;
  const Value F = n.get("fx");
  for (size_t i = 0; i < F.size(); ++i) {
    const std::string id = text(F.at(i).get("id"));
    if (id == fm::scene::kOwnFx || id == fm::scene::kStageFx) { fx.push_back(F.at(i)); continue; }  // behind the devices: not in the sound
    fm::ObjBuilder o;
    o.set(fm::key("type"), Value::str("standin"));
    o.set(fm::key("id"), Value::str("x~" + id));
    o.set(fm::key("p"), fm::emptyObj());
    fx.push_back(o.build());
  }
  for (const char* k : {"inst", "clips", "rec", "ain", "slide", "npmpe"}) n = fm::objWithout(n, fm::key(k));
  n = fm::objWith(n, fm::key("kind"), Value::str("audio"));
  n = fm::objWith(n, fm::key("fx"), fm::makeArr(std::move(fx)));
  return fm::objWith(n, fm::key("aclips"), fm::makeArr({clipOf(f, beats, bpm)}));
}
}  // namespace

bool Song::devicesMissing(int ti) const {
  if (ti < 0 || ti >= (int)tracks.size() || tracks[(size_t)ti].bus || tracks[(size_t)ti].group || tracks[(size_t)ti].frozen) return false;
  if (plugsMissing(ti)) return true;
  const Value t = trackValue(ti), F = t.get("fx");
  auto unknown = [](const Value& d, bool inst) {
    if (!d.isObj() || dev::songPlug(d).isObj()) return false;
    const std::string type = dev::deviceType(d);
    return !type.empty() && !dev::Catalog::get().find(type, inst);
  };
  if (unknown(t.get("inst"), true)) return true;
  if (fm::scene::truthy(t.get("fxByp"))) return false;
  for (size_t i = 0; i < F.size(); ++i) if (!(F.at(i).get("on").isBool() && !F.at(i).get("on").boolean()) && unknown(F.at(i), false)) return true;
  return false;
}

bool Song::playsFinished(int ti) const {
  if (ti < 0 || ti >= (int)tracks.size() || tracks[(size_t)ti].frozen) return false;
  const auto f = finished.find(tracks[(size_t)ti].id);
  return f != finished.end() && (!f->second.still || f->second.still(value(), tracks[(size_t)ti].id));
}

std::string Song::trackClipsJson(const std::string& track) const {  // (a track that comes back from the launcher)
  if (!playsFinished(trackIndex(track))) return playNodeJson(track, heardClips(track));
  const Finished& f = finished.at(track);
  return "{\"aclips\":[" + fm::json::toText(clipOf(f, beatsFor(0, f.secs), bpm)) + "]}";
}

Value Song::finishedInScene(const Value& sc, const Value& from, const std::function<bool(const std::string& track)>& launched) const {
  if (finished.empty()) return sc;
  const Value N = sc.get("nodes");
  std::vector<Value> nodes;
  bool any = false;
  for (size_t i = 0; i < N.size(); ++i) {
    Value n = N.at(i);
    const std::string id = text(n.get("id"));
    const auto f = finished.find(id);
    const int ti = f == finished.end() ? -1 : trackIndex(id);
    if (ti >= 0 && !tracks[(size_t)ti].frozen && !launched(id) && (!f->second.still || f->second.still(from, id))) {
      n = plays(n, f->second, beatsFor(0, f->second.secs), bpm);
      any = true;
    }
    nodes.push_back(n);
  }
  return any ? fm::objWith(sc, fm::key("nodes"), fm::makeArr(std::move(nodes))) : sc;
}

// Listen: one track sounds as somebody offers it. It is heard also when it is muted here, and when it is not here at all
Value Song::listenInScene(const Value& sc) const {
  if (!listenTo) return sc;
  const Value N = sc.get("nodes");
  const double beats = beatsFor(0, listenTo->sound.secs);
  std::vector<Value> nodes;
  bool there = false;
  for (size_t i = 0; i < N.size(); ++i) {
    Value n = N.at(i);
    if (text(n.get("id")) == listenTo->track) {
      n = fm::objWithout(plays(n, listenTo->sound, beats, bpm), fm::key("hush"));
      n = fm::objWith(n, fm::key("vol"), Value::num(listenTo->vol));
      there = true;
    }
    nodes.push_back(n);
  }
  Value in = sc.get("inputs");
  if (!there) {
    fm::ObjBuilder n, c;
    n.set(fm::key("id"), Value::str(listenTo->track));
    n.set(fm::key("vol"), Value::num(listenTo->vol));
    n.set(fm::key("pan"), Value::num(listenTo->pan));
    nodes.push_back(plays(n.build(), listenTo->sound, beats, bpm));
    c.set(fm::key("from"), Value::str(listenTo->track));
    std::vector<Value> m;
    for (size_t i = 0; i < in.get("@master").size(); ++i) m.push_back(in.get("@master").at(i));
    m.push_back(c.build());
    in = fm::objWith(in, fm::key("@master"), fm::makeArr(std::move(m)));
  }
  return fm::objWith(fm::objWith(sc, fm::key("nodes"), fm::makeArr(std::move(nodes))), fm::key("inputs"), in);
}

}  // namespace fn::song
