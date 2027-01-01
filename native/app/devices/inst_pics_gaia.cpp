// Fortuan Native: the picture of Gaia (type "gaia"; instruments/gaia.cpp, engine/core/dev_gaia.h). The Earth as it looks
// from space: land and sea, lit where the sun stands on the day and at the time the device keeps (core/earth.h), the lights
// of cities on the night side. A drag turns it (the near side follows the hand); while it sounds it turns slowly by itself.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "../../engine/core/earth.h"
#include "devices/gaia_time.h"
#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkImage.h"
#include "include/core/SkSamplingOptions.h"

namespace fn::dev {
using namespace pic;

namespace {
constexpr double kPi = 3.14159265358979, kRad = kPi / 180;
const uint8_t kLand[8100] = {
#include "devices/gaia_land.inc"
};
bool land(double lat, double lon) {
  const int y = std::clamp((int)std::floor(90 - lat), 0, 179), x = (((int)std::floor(lon + 180)) % 360 + 360) % 360, i = y * 360 + x;
  return kLand[i >> 3] >> (i & 7) & 1;
}
constexpr float kCity[][2] = {{52, 5}, {51, 0}, {48, 2}, {52, 13}, {41, 12}, {55, 37}, {30, 31}, {6, 3}, {-26, 28}, {25, 55}, {19, 73}, {28, 77}, {13, 100}, {31, 121}, {35, 139},
                             {37, 127}, {1, 104}, {-33, 151}, {40, -74}, {34, -118}, {41, -87}, {19, -99}, {-23, -46}, {-34, -58}, {4, -74}, {45, -73}, {24, 90}, {33, 44}, {41, 29}, {23, 113}};

// how the hand has turned each device's globe: a view, not a sound, so the song does not keep it
struct Look { double lon = 1000, lat = 18; };
std::map<std::string, Look>& looks() { static std::map<std::string, Look> m; return m; }

// the time that lights it: the one set, or by song position: where the song is (`utc` from the engine), else its start
double utcOf(const V& v, double playing = -1) {
  if (v.text("clock", "song") == "set") return v("utc", 12);
  return playing >= 0 ? playing : al::earth::songUtc(0, v("daybars", 64), v("lon", 0));
}
al::earth::Sun sunOf(const V& v, double playing = -1) { return al::earth::sun(v("date", 80), utcOf(v, playing)); }
Look lookOf(const PicArgs& a) {
  auto it = looks().find(a.s.id + a.d.type);
  if (it != looks().end()) return it->second;
  Look l; l.lon = al::earth::sun(V{a.d, a.s}("date", 80), 12).lon + 8;   // turned a little from where the sun is at noon UTC
  return l;
}

struct Disc { float cx, cy, r; };
Disc discOf(SkSize z) { const float r = std::max(20.f, std::min(z.width() / 2 - 10, (z.height() - 34) / 2)); return {z.width() / 2, r + 8, r}; }

// the globe itself, `px` pixels wide. One table per size and tilt says where each pixel lies; turning only adds to the longitude
sk_sp<SkImage> globe(int px, double clon, double clat, al::earth::Sun sp) {
  struct At { float lat, lon, x, y, z, a; };
  static int tablePx = 0;
  static double tableLat = 1e9;
  static std::vector<At> table;
  if (tablePx != px || tableLat != clat) {
    tablePx = px, tableLat = clat;
    table.assign((size_t)px * px, At{0, 0, 0, 0, 0, -1});
    const double r = px / 2.0 - 1, sl = std::sin(clat * kRad), cl = std::cos(clat * kRad);
    for (int j = 0; j < px; ++j) for (int i = 0; i < px; ++i) {
      const double x = (i - px / 2.0 + .5) / r, y = (px / 2.0 - j - .5) / r, q = x * x + y * y;
      if (q > 1) continue;
      const double z = std::sqrt(1 - q), up = y * cl + z * sl, out = z * cl - y * sl;
      table[(size_t)j * px + i] = {(float)(std::asin(std::clamp(up, -1.0, 1.0)) / kRad), (float)(std::atan2(x, out) / kRad), (float)x, (float)y, (float)z, (float)std::min(1.0, (1 - std::sqrt(q)) * r)};
    }
  }
  // the sun as the eye sees it
  const double d = (sp.lon - clon) * kRad, p = sp.lat * kRad, t = clat * kRad;
  const float sx = (float)(std::cos(p) * std::sin(d)), sy = (float)(std::cos(t) * std::sin(p) - std::sin(t) * std::cos(p) * std::cos(d)),
              sz = (float)(std::sin(t) * std::sin(p) + std::cos(t) * std::cos(p) * std::cos(d));
  SkBitmap bm;
  bm.allocPixels(SkImageInfo::MakeN32Premul(px, px));
  for (int j = 0; j < px; ++j) {
    uint32_t* row = bm.getAddr32(0, j);
    for (int i = 0; i < px; ++i) {
      const At& q = table[(size_t)j * px + i];
      if (q.a < 0) { row[i] = 0; continue; }
      const float lit = q.x * sx + q.y * sy + q.z * sz, day = std::clamp(lit * 5 + .5f, 0.f, 1.f), k = .35f + .65f * std::max(0.f, lit);
      const double lon = clon + q.lon;
      const bool L = land(q.lat, lon), ice = L && std::fabs(q.lat) > 68;
      const float dr = ice ? 225.f : L ? 92.f : 38.f, dg = ice ? 232.f : L ? 150.f : 100.f, db = ice ? 240.f : L ? 86.f : 178.f;
      const float nr = L ? 44.f : 11.f, ng = L ? 56.f : 20.f, nb = L ? 74.f : 44.f, rim = (1 - q.z) * (1 - q.z) * day;   // the air at the edge
      const auto mix = [&](float dayC, float night, float air) { return (U8CPU)std::clamp(dayC * k * day + night * (1 - day) + air * rim, 0.f, 255.f); };
      row[i] = SkPreMultiplyARGB((U8CPU)(q.a * 255), mix(dr, nr, 40), mix(dg, ng, 90), mix(db, nb, 150));
    }
  }
  bm.setImmutable();
  return bm.asImage();
}

void drawGlobe(SkCanvas* c, const PicArgs& a, const Disc& D, double spin, double utc = -1) {
  const V v{a.d, a.s};
  const Look look = lookOf(a);
  const al::earth::Sun sp = sunOf(v, utc);
  const double clon = look.lon - spin - v("turn", 0), clat = look.lat;
  const int px = std::clamp((int)std::lround(D.r * 4), 40, a.thumb ? 120 : 340);
  c->drawImageRect(globe(px, clon, clat, sp), SkRect::MakeXYWH(D.cx - D.r, D.cy - D.r, D.r * 2, D.r * 2), SkSamplingOptions(SkFilterMode::kLinear));
  // city lights, where it is night
  for (const auto& q : kCity) {
    const double la = q[0] * kRad, d = (q[1] - clon) * kRad, t = clat * kRad;
    const double z = std::sin(t) * std::sin(la) + std::cos(t) * std::cos(la) * std::cos(d);
    if (z < .1 || al::earth::height(sp, q[0], q[1]) > -.05) continue;
    const double x = std::cos(la) * std::sin(d), y = std::cos(t) * std::sin(la) - std::sin(t) * std::cos(la) * std::cos(d);
    c->drawCircle(D.cx + (float)x * D.r, D.cy - (float)y * D.r, std::max(.8f, D.r / 90), fill(0xffffd884));
  }
  c->drawCircle(D.cx, D.cy, D.r + .5f, stroke(withAlpha(a.col, .45f), 1.2f));
}

std::string toneLine(const V& v) {
  const std::string t = v.text("tone", "off");
  for (const auto& q : al::earth::kTones) if (t == q.id) return fmt("%.2f Hz \xC2\xB7 %s", q.hz, q.name);
  return "Tone off";
}

void foot(SkCanvas* c, SkSize z, const PicArgs& a) {
  const V v{a.d, a.s};
  const double utc = utcOf(v);
  const int h = (int)utc % 24, m = (int)((utc - std::floor(utc)) * 60);
  text(c, a, toneLine(v), 8, z.height() - 8, white(.75f), 10);
  text(c, a, fmt("%02d:%02d UTC", h, m), z.width() - 8, z.height() - 8, white(.45f), 10, 2);
}

void paint(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  c->drawRect(SkRect::MakeSize(z), fill(wellGround(0xff0b0f1a)));
  const Disc D = discOf(z);
  if (a.thumb) { const float r = std::min(z.width(), z.height()) / 2 - 3; drawGlobe(c, a, {z.width() / 2, z.height() / 2, r}, 0); return; }
  if (!a.under) drawGlobe(c, a, D, 0);
  foot(c, z, a);
}
// while it sounds: rings that leave with the loudness, and the globe turning if Globe says so
void move(SkCanvas* c, SkSize z, const PicArgs& a, const PicUi&) {
  SkAutoCanvasRestore keep(c, true);
  c->clipRect(SkRect::MakeSize(z));   // the rings end at the picture's edge
  const Disc D = discOf(z);
  const double now = a.heard->now;
  double loud = 0;
  if (!a.heard->report.empty()) loud = clampd(a.heard->report[0] * 3, 0, 1);
  else for (const auto& n : a.heard->notes) if (n.held()) loud = std::max(loud, (double)n.vel);
  for (int i = 0; i < 3 && loud > .01; ++i) {
    const double u = std::fmod(now / 2.4 + i / 3.0, 1.0);
    c->drawCircle(D.cx, D.cy, D.r + (float)u * 8, stroke(withAlpha(a.col, (float)(loud * .5 * (1 - u))), 1.2f));
  }
  const V v{a.d, a.s};
  const std::string spin = v.text("spin", "hand");
  double turnedBy = 0;
  if (spin == "slow") turnedBy = now * 6;                                                             // one turn a minute
  if (spin == "sync") turnedBy = now * 360 / (std::max(1.0, std::atof(v.text("spinrate", "4").c_str())) * 4 * beatSecs());
  drawGlobe(c, a, D, std::fmod(turnedBy, 360.0), a.heard->report.size() > 2 ? a.heard->report[2] : -1);
}

bool press(const DeviceDef& d, const DeviceState& s, SkSize z, SkPoint p, PicHandle& h) {
  const Disc D = discOf(z);
  if (std::hypot(p.x() - D.cx, p.y() - D.cy) > D.r) return false;
  const std::string key = s.id + d.type;
  const Look from = lookOf(PicArgs{d, s, d.color, ui::pageTheme()});
  const double turn = V{d, s}("turn", 0), k = 90 / D.r;
  h = handle("turn", p.x(), p.y(), SK_ColorWHITE, "Globe", {"turn"}, nullptr);
  h.look = PicHandle::Box;
  h.box = SkRect::MakeXYWH(D.cx - D.r, D.cy - D.r, D.r * 2, D.r * 2);
  h.set = [key, from, turn, k](DeviceState& q, SkPoint, SkPoint by) {
    q.v["turn"] = clampd(std::round(turn + by.x() * k), -180, 180);   // the near side follows the hand
    looks()[key] = {from.lon, clampd(from.lat + by.y() * k, -60, 60)};
  };
  return true;
}
const char* turns(const DeviceState&, SkSize z, SkPoint p) {
  const Disc D = discOf(z);
  return std::hypot(p.x() - D.cx, p.y() - D.cy) <= D.r ? "Drag to turn the Earth: across changes the sound" : nullptr;
}

const std::vector<PicTool> kTools = {{"now", "Now", "Light the globe for this moment and your time zone"}};
bool tool(const DeviceDef&, DeviceState& s, const std::string& id, std::vector<std::string>& keys) {
  if (id != "now") return false;
  setEarthNow(s);
  s.s["clock"] = "set";
  keys = {"utc", "date", "lon", "clock"};
  return true;
}

// one grab point under the globe: along it the turn by hand, as a drag on the globe does
void turnHandles(const DeviceDef& d, const DeviceState& s, SkSize z, const PicUi&, std::vector<PicHandle>& hs) {
  const Disc D = discOf(z);
  const double turn = V{d, s}("turn", 0), r = D.r;
  hs.push_back(handle("turn", float(D.cx + turn / 180 * r * .8), float(D.cy + r - 7), SK_ColorWHITE, "Turn", {"turn"},
                      [cx = D.cx, r](DeviceState& q, SkPoint p, SkPoint) { q.v["turn"] = clampd(std::round((p.x() - cx) / (r * .8) * 180), -180, 180); }));
}
void set(InstPic& p) {
  p.handles = turnHandles;
  p.width = 230;
  p.paint = paint;
  p.press = press;
  p.turns = turns;
  p.move = move;
  p.tools = &kTools;
  p.tool = tool;
}
}  // namespace

void addPicsGaia(std::map<std::string, InstPic>& o) {
  InstPic& p = o["gaia"];
  set(p);
  p.hear = false;
  p.hearPitch = 55;
}
void gaiaFxPic(std::map<std::string, InstPic>& o) {
  InstPic& p = o["gaia"];
  set(p);
  p.told = [](const std::vector<float>& r) { return !r.empty() && r[0] > 3e-4f; };
}
}  // namespace fn::dev
