// Fortuan Native: copies of effects that still turn, the song's side (docs/native-ui/changeable-copies.md). An effect becomes
// {id, on, type: "fcopy~...", p: {its dials by the keys they had, cpmix, fc: what was learned (native/engine/core/dev_fcopy.h)},
// orig: the effect itself}. It keeps its id, so lanes and modulators go on moving its dials, before and after.
// "Takes" are of the whole track: it is frozen up to the effect (Song::freezeTrack), and the copy stands first in what stays live.
#include <algorithm>
#include <cmath>

#include "devices/copy_def.h"
#include "devices/song_link.h"
#include "edits.h"
#include "json.h"
#include "scene.h"
#include "song/song.h"

namespace fn::song {
using fm::Value;
namespace {
Value N(double d) { return Value::num(d); }
Value with(const Value& o, const char* k, Value v) { return fm::objWith(o, fm::key(k), std::move(v)); }
}  // namespace

// the effect a copy was made of, with the dials as they stand on the copy; anything else as it is
Value realFx(const Value& f, Song::FxMoved* moved = nullptr) {
  dev::CopyFace c;
  Value o = f.get("orig");
  if (!o.isObj() || !dev::isFxCopy(f.get("type").str()) || !dev::readCopyType(std::string(f.get("type").str()), c)) return f;
  const Value plug = dev::songPlug(o), P = f.get("p");
  if (moved && plug.isObj()) moved->plug = std::string(plug.get("key").str());
  if (plug.isObj() && Song::plugPlace) {
    const auto at = Song::plugPlace(std::string(plug.get("path").str()), std::string(plug.get("uid").str()), std::string(plug.get("name").str()));
    if (!at.path.empty() && at.path != plug.get("path").str()) o = with(o, "p", with(o.get("p"), "path", Value::str(at.path)));
  }
  for (const dev::CopyDial& d : c.dials) {
    const Value v = P.get(d.k);
    if (!v.isNum() || std::fabs(v.num() - d.def) <= 1e-6 * (d.hi - d.lo)) continue;  // not touched
    if (plug.isObj()) { if (moved) moved->to.push_back({d.k, (v.num() - d.lo) / (d.hi - d.lo)}); }
    else o = with(o, "p", fm::objWith(o.get("p").isObj() ? o.get("p") : fm::emptyObj(), fm::key(d.k), v));
  }
  if (!f.get("on").isNull()) o = with(o, "on", f.get("on"));
  return o;
}

int Song::fxAt(int ti, const std::string& fx) const {
  if (ti < 0 || ti >= (int)tracks.size()) return -1;
  const Value F = trackValue(ti).get("fx");
  for (size_t i = 0; i < F.size(); ++i) if (F.at(i).get("id").str() == fx) return (int)i;
  return -1;
}
bool Song::isFxCopy(int ti, const std::string& fx) const {
  const int i = fxAt(ti, fx);
  return i >= 0 && dev::isFxCopy(trackValue(ti).get("fx").at((size_t)i).get("type").str());
}

std::string Song::fxCopyScene(int ti, const Value& fx, const std::string& wav, double secs, double sr) const {
  if (ti < 0 || ti >= (int)tracks.size()) return "";
  const std::string id = tracks[(size_t)ti].id;
  fm::ObjBuilder t;
  t.set(fm::key("id"), Value::str(id));
  t.set(fm::key("name"), Value::str("Copy"));
  t.set(fm::key("kind"), Value::str("audio"));
  t.set(fm::key("vol"), N(1));
  t.set(fm::key("pan"), N(0));
  t.set(fm::key("fx"), fm::makeArr({with(fx, "on", Value::boolean(true))}));
  t.set(fm::key("clips"), fm::emptyArr());
  Value one = with(fm::objWithout(value(), fm::key("hg")), "tracks", fm::makeArr({t.build()}));
  one = with(with(one, "mfx", fm::emptyArr()), "noStandby", Value::boolean(true));
  one = with(fm::objWithout(one, fm::key("space")), "master", N(1));
  Value sc = with(sceneFrom(one, sr, fAudioDir), "master", N(1));
  std::vector<Value> nodes;
  for (size_t i = 0; i < sc.get("nodes").size(); ++i) {
    Value n = sc.get("nodes").at(i);
    if (n.get("id").str() == id) {
      fm::ObjBuilder c;
      c.set(fm::key("file"), Value::str(wav));
      c.set(fm::key("id"), Value::str("learn"));
      c.set(fm::key("src"), Value::str("learn"));
      c.set(fm::key("at"), N(0));
      c.set(fm::key("off"), N(0));
      c.set(fm::key("dur"), N(beatsFor(0, secs) * 60 / bpm));
      c.set(fm::key("gain"), N(1));
      n = with(with(n, "kind", Value::str("audio")), "aclips", fm::makeArr({c.build()}));
    }
    nodes.push_back(n);
  }
  return fm::json::toText(with(sc, "nodes", fm::makeArr(std::move(nodes))));
}

bool Song::keepFx(int ti, const std::string& fx, const std::string& type, const Value& p) {
  const int at = fxAt(ti, fx);
  if (at < 0 || isFxCopy(ti, fx) || !p.isObj()) return false;
  return editTracks({ti}, "Learned copy of effect", [&](Value& t) {
    std::vector<Value> F;
    for (size_t i = 0; i < t.get("fx").size(); ++i) {
      Value f = t.get("fx").at(i);
      if ((int)i == at) f = with(with(with(f, "type", Value::str(type)), "p", p), "orig", f);
      F.push_back(f);
    }
    t = with(t, "fx", fm::makeArr(std::move(F)));
  });
}

bool Song::keepFxTakes(int ti, const std::string& fx, const std::string& type, const Value& p, const std::string& buf, double gainDb) {
  const int at = fxAt(ti, fx);
  if (at < 0 || isFxCopy(ti, fx) || liveFxFrom(ti, Render::Post, at) != at + 1) return false;
  const Value f = trackValue(ti).get("fx").at((size_t)at);
  const size_t steps = history().undoSteps().size();
  if (!freezeTrack(ti, Render::Post, buf, gainDb, at)) return false;
  const bool ok = editTracks({ti}, "Freeze track", [&](Value& t) {
    std::vector<Value> F{with(with(with(f, "type", Value::str(type)), "p", p), "orig", f)};
    for (size_t i = 0; i < t.get("fx").size(); ++i) F.push_back(t.get("fx").at(i));
    t = with(t, "fx", fm::makeArr(std::move(F)));
  });
  squashSince(steps, "Freeze track and keep dials");
  return ok;
}

bool Song::dropFxCopy(int ti, const std::string& fx, FxMoved* moved) {
  const int at = fxAt(ti, fx);
  if (at < 0 || !isFxCopy(ti, fx) || tracks[(size_t)ti].frozen) return false;
  const Value real = realFx(trackValue(ti).get("fx").at((size_t)at), moved);
  if (dev::isFxCopy(real.get("type").str())) return false;
  return editTracks({ti}, "Real effect back", [&](Value& t) {
    std::vector<Value> F;
    for (size_t i = 0; i < t.get("fx").size(); ++i) F.push_back((int)i == at ? real : t.get("fx").at(i));
    t = with(t, "fx", fm::makeArr(std::move(F)));
  });
}

std::vector<Song::FxMoved> Song::takesMoved(int ti) const {
  std::vector<FxMoved> out;
  if (ti < 0 || ti >= (int)tracks.size() || !tracks[(size_t)ti].frozen) return out;
  const Value F = trackValue(ti).get("fx"), was = trackValue(ti).get("frz").get("fx");
  for (size_t i = 0; i < F.size(); ++i) {
    bool takes = false;
    for (size_t k = 0; k < was.size(); ++k) takes |= was.at(k).get("id").str() == F.at(i).get("id").str() && !dev::isFxCopy(was.at(k).get("type").str());
    FxMoved m;
    if (takes) realFx(F.at(i), &m);
    if (!m.plug.empty() && !m.to.empty()) out.push_back(m);
  }
  return out;
}

}  // namespace fn::song
