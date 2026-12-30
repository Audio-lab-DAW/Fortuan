// Fortuan Native: Freeze that keeps dials, the song's side (docs/native-ui/changeable-copies.md). The track's instrument becomes a
// recorded copy, {preset: "pcopy~...", cp: what was recorded (native/instruments/pcopy.cpp), its dials by the keys they had,
// orig: the instrument itself}. Lanes and modulators name a dial by its key, so they go on moving it, before and after.
#include <algorithm>
#include <cmath>

#include "devices/copy_def.h"
#include "devices/song_link.h"
#include "edits.h"
#include "json.h"
#include "song/song.h"

namespace fn::song {
using fm::Value;
namespace {
Value N(double d) { return Value::num(d); }
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o, fm::key(k), std::move(v)); }
}  // namespace

std::string Song::copyScene(int ti, const Value& inst, const std::vector<CopyNote>& notes, double sr) const {
  if (ti < 0 || ti >= (int)tracks.size()) return "";
  std::vector<Value> ns;
  double end = 1;
  for (const CopyNote& n : notes) {
    const double a = tempo.beatOf(n.at), b = tempo.beatOf(n.at + n.len);
    fm::ObjBuilder o;
    o.set(fm::key("p"), N(n.p));
    o.set(fm::key("s"), N(a));
    o.set(fm::key("l"), N(b - a));
    o.set(fm::key("v"), N(n.v));
    ns.push_back(o.build());
    end = std::max(end, b);
  }
  fm::ObjBuilder c;
  c.set(fm::key("id"), Value::str("cpnotes"));
  c.set(fm::key("start"), N(0));
  c.set(fm::key("len"), N(std::ceil(end + 1)));
  c.set(fm::key("notes"), fm::makeArr(std::move(ns)));
  const Value was = trackValue(ti);
  fm::ObjBuilder t;
  for (const char* k : {"id", "name", "kind"}) if (!was.get(k).isNull()) t.set(fm::key(k), was.get(k));
  t.set(fm::key("vol"), N(1));
  t.set(fm::key("pan"), N(0));
  t.set(fm::key("inst"), inst);
  t.set(fm::key("fx"), fm::emptyArr());
  t.set(fm::key("clips"), fm::makeArr({c.build()}));
  Value one = with(fm::objWithout(value(), fm::key("hg")), "tracks", fm::makeArr({t.build()}));
  one = with(with(one, "mfx", fm::emptyArr()), "noStandby", Value::boolean(true));
  one = with(fm::objWithout(one, fm::key("space")), "master", N(1));
  return fm::json::toText(with(sceneFrom(one, sr, fAudioDir), "master", N(1)));  // no headroom, no master
}

bool Song::isCopy(int ti) const { return ti >= 0 && ti < (int)tracks.size() && dev::isCopy(trackValue(ti).get("inst").get("preset").str()); }

bool Song::keepDials(int ti, const Value& copy) {
  if (ti < 0 || ti >= (int)tracks.size() || isCopy(ti) || !copy.isObj()) return false;
  return editTracks({ti}, "Freeze and keep dials", [&](Value& t) { t = with(t, "inst", with(copy, "orig", t.get("inst"))); });
}

bool Song::dropCopy(int ti, std::string* plug, std::vector<std::pair<std::string, double>>* moved) {
  if (!isCopy(ti)) return false;
  const Value I = trackValue(ti).get("inst");
  Value o = I.get("orig");
  dev::CopyFace f;
  if (!o.isObj() || !dev::readCopyType(std::string(I.get("preset").str()), f)) return false;
  const Value p = dev::songPlug(o);
  if (p.isObj() && plug) *plug = std::string(p.get("key").str());
  if (p.isObj() && plugPlace) {  // the song may have come from another computer since
    const PlugPlace at = plugPlace(std::string(p.get("path").str()), std::string(p.get("uid").str()), std::string(p.get("name").str()));
    if (!at.path.empty() && at.path != p.get("path").str()) o = with(o, "vst3", with(p, "path", Value::str(at.path)));
  }
  for (const dev::CopyDial& d : f.dials) {
    const Value v = I.get(d.k);
    if (!v.isNum() || std::fabs(v.num() - d.def) <= 1e-6 * (d.hi - d.lo)) continue;  // not touched
    if (p.isObj()) { if (moved) moved->push_back({d.k, (v.num() - d.lo) / (d.hi - d.lo)}); }
    else o = fm::objWith(o, fm::key(d.k), v);
  }
  return editTracks({ti}, "Unfreeze track", [&](Value& t) { t = with(t, "inst", o); });
}

}  // namespace fn::song
