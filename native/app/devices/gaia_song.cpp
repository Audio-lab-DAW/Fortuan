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

}  // namespace fn::dev
