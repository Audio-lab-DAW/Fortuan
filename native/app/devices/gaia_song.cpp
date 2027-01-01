// Fortuan Native: Gaia and the song (gaia_time.h). The tuning is the song's own (song/tuning.h): Gaia only turns it.
#include <ctime>

#include "../../engine/core/earth.h"
#include "devices/gaia_time.h"
#include "devices/catalog.h"
#include "song/tuning.h"

namespace fn::dev {

void setEarthNow(DeviceState& s) {
  const std::time_t now = std::time(nullptr);
  std::tm u{}, l{};
#ifdef _WIN32
  gmtime_s(&u, &now);
  localtime_s(&l, &now);
#else
  gmtime_r(&now, &u);
  localtime_r(&now, &l);
#endif
  double zone = (l.tm_hour - u.tm_hour) + (l.tm_min - u.tm_min) / 60.0;
  if (zone > 14) zone -= 24;
  if (zone < -12) zone += 24;
  s.v["utc"] = (int)((u.tm_hour + u.tm_min / 60.0) * 100) / 100.0;
  s.v["date"] = u.tm_yday + 1 > 365 ? 365 : u.tm_yday + 1;
  s.v["lon"] = zone * 15 > 180 ? 180 : zone * 15;
}

bool earthTuning(const fm::Value& tun, const std::string& tone, double pull, fm::Value& out) {
  const double hz = al::earth::toneHz(tone);
  if (hz <= 0) return false;
  song::Tuning t = song::Tuning::of(tun);
  double target = 432;
  if (tone != "a432") {
    song::Tuning h = t;
    h.a4 = 440;
    if (h.hear(hz) < 0) return false;
    target = h.a4;
  }
  t.a4 = 440 + (target - 440) * std::clamp(pull, 0.0, 100.0) / 100;
  out = t.value();
  return true;
}

std::function<void(double)>& songTempo() {
  static std::function<void(double)> f;
  return f;
}

fm::Value earthSaved(const fm::Value& v) {
  using fm::Value;
  if (v.isArr()) {
    std::vector<Value> xs;
    for (size_t i = 0; i < v.size(); ++i) {
      Value q = earthSaved(v.at(i));
      if (xs.empty() && q.sameNode(v.at(i))) continue;
      if (xs.empty()) for (size_t k = 0; k < i; ++k) xs.push_back(v.at(k));
      xs.push_back(std::move(q));
    }
    if (xs.empty()) return v;
    return fm::makeArr(std::move(xs));
  }
  if (!v.isObj()) return v;
  Value o = v;
  for (uint32_t i = 0; i < v.obj()->size(); ++i) {
    const Value was = v.obj()->valAt(i);
    if (!was.isObj() && !was.isArr()) continue;
    Value q = earthSaved(was);
    if (!q.sameNode(was)) o = fm::objWith(o, v.obj()->keyAt(i), std::move(q));
  }
  if (v.get("type").str() != "gaia") return o;
  const Value p = o.get("p");   // an effect's values stand in "p", an instrument's beside its type
  const bool fx = p.isObj();
  Value q = fx ? p : o;
  if (q.get("clock").str() != "saved") return o;
  DeviceState now;
  setEarthNow(now);
  for (const char* k : {"utc", "date", "lon"})
    if (!q.get(k).isNum() || q.get(k).num() != now.v[k]) q = fm::objWith(q, fm::key(k), Value::num(now.v[k]));
  if (!fx) return q;
  return q.sameNode(p) ? o : fm::objWith(o, fm::key("p"), std::move(q));
}

fm::Value earthSavedSong(const fm::Value& song) {
  using fm::Value;
  Value o = song;
  const auto put = [](Value& at, const char* k) {
    const Value was = at.get(k);
    if (was.isNull()) return;
    Value q = earthSaved(was);
    if (!q.sameNode(was)) at = fm::objWith(at, fm::key(k), std::move(q));
  };
  put(o, "mfx");
  const Value T = song.get("tracks");
  std::vector<Value> ts;
  bool moved = false;
  for (size_t i = 0; i < T.size(); ++i) {
    Value t = T.at(i);
    put(t, "inst");
    put(t, "fx");
    moved |= !t.sameNode(T.at(i));
    ts.push_back(std::move(t));
  }
  return moved ? fm::objWith(o, fm::key("tracks"), fm::makeArr(std::move(ts))) : o;
}

}  // namespace fn::dev
