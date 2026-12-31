// Fortuan Native: the picture of Gaia (type "gaia"; instruments/gaia.cpp, engine/core/dev_gaia.h). The Earth as it looks
// from space, lit where the sun stands on the day and at the time the device keeps (core/earth.h), or the body the tone comes
// from: the Moon, a planet, ʻOumuamua (gaia_bodies.h). A drag turns it (the near side follows the hand); while it sounds it turns slowly by itself.
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "../../engine/core/earth.h"
#include "devices/gaia_bodies.h"
#include "devices/gaia_time.h"
#include "devices/inst_pics_kit.h"
#include "devices/live_kit.h"
#include "include/core/SkImage.h"
#include "include/core/SkSamplingOptions.h"

namespace fn::dev {
using namespace pic;

namespace {
// how the hand has turned each device's globe: a view, not a sound, so the song does not keep it
struct Look { double lon = 1000, lat = 18; };
std::map<std::string, Look>& looks() { static std::map<std::string, Look> m; return m; }

// the time that lights it: the one set, or by song position: where the song is (`utc` from the engine), else its start
double utcOf(const V& v, double playing = -1) {
  if (!al::earth::fromSong(v.text("clock", "song"))) return v("utc", 12);
  return playing >= 0 ? playing : al::earth::songUtc(0, v("daybars", 64), v("lon", 0));
}
std::string bodyNow(const V& v) {
  const std::string b = al::earth::bodyOf(v.text("body", "tone"), v.text("tone", "off"));
  return bodyIs(b) ? b : "earth";
}
al::earth::Sun sunOf(const V& v, double playing = -1) { return al::earth::sun(v("date", 80), utcOf(v, playing)); }
Look lookOf(const PicArgs& a) {
  auto it = looks().find(a.s.id + a.d.type);
  if (it != looks().end()) return it->second;
  Look l;
  const std::string body = bodyNow(V{a.d, a.s});
  if (body != "earth") l.lat = body == "moon" ? 0 : body == "pluto" ? 32 : body == "saturn" ? 20 : 10;   // the side it is known by
  l.lon = al::earth::sun(V{a.d, a.s}("date", 80), 12).lon + 8;   // turned a little from where the sun is at noon UTC
  return l;
}

struct Disc { float cx, cy, r; };
Disc discOf(SkSize z) { const float r = std::max(20.f, std::min(z.width() / 2 - 10, (z.height() - 34) / 2)); return {z.width() / 2, r + 8, r}; }

void drawGlobe(SkCanvas* c, const PicArgs& a, const Disc& D, double spin, double utc = -1, bool fast = false) {
  const V v{a.d, a.s};
  const std::string body = bodyNow(v);
  const bool earth = body == "earth";
  const Look look = lookOf(a);
  if (utc < 0) utc = utcOf(v);
  const double clon = (earth ? look.lon : 0) - spin - v("turn", 0), hour = std::fmod(utc + v("lon", 0) / 15 + 48, 24.0);
  int px = std::clamp((int)std::lround(D.r * 4), 40, a.thumb ? 120 : 340);
  if (fast) px /= 2;  // it goes by too fast to see more, and it is drawn anew for every frame
  c->drawImageRect(bodyKept(body, px, clon, look.lat, sunOf(v, utc), hour), SkRect::MakeXYWH(D.cx - D.r, D.cy - D.r, D.r * 2, D.r * 2), SkSamplingOptions(SkFilterMode::kLinear));
  if (earth) c->drawCircle(D.cx, D.cy, D.r + .5f, stroke(withAlpha(a.col, .45f), 1.2f));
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
  // Ceremony counts: how far the round is, as an arc, and the count itself
  const int rounds = v.text("cere", "off") == "on" ? std::atoi(v.text("count", "off").c_str()) : 0;
  if (rounds > 0 && a.heard->report.size() > 4 && a.heard->report[3] > 0) {
    const float at = a.heard->report[3];
    c->drawArc(SkRect::MakeLTRB(D.cx - D.r - 4, D.cy - D.r - 4, D.cx + D.r + 4, D.cy + D.r + 4), -90, 360 * at / (float)rounds, false, stroke(withAlpha(a.col, .9f), 2));
    text(c, a, fmt("%d / %d", (int)at, rounds), 8, 14, white(.85f), 11);
    if (a.heard->report[4] > 0) text(c, a, fmt("Round %d", (int)a.heard->report[4] + 1), z.width() - 8, 14, white(.5f), 10, 2);
  }
  const std::string spin = v.text("spin", "hand");
  double turnedBy = 0, speed = 6;   // degrees a second
  if (spin == "slow") turnedBy = now * speed;                                                             // one turn a minute
  if (spin == "sync") speed = 360 / (std::max(1.0, std::atof(v.text("spinrate", "4").c_str())) * 4 * beatSecs()), turnedBy = now * speed;
  drawGlobe(c, a, D, std::fmod(turnedBy, 36000.0), a.heard->report.size() > 2 ? a.heard->report[2] : -1, spin == "sync" && speed > 20);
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
  return std::hypot(p.x() - D.cx, p.y() - D.cy) <= D.r ? "Drag to turn it: across changes the sound" : nullptr;
}

const std::vector<PicTool> kTools = {{"now", "Now", "Light the globe for this moment and your time zone"},
                                   {"bpm", "117.45 BPM", "Song tempo at which sixteenths come 7.83 times a second. Again: the tempo before"}};
bool tool(const DeviceDef&, DeviceState& s, const std::string& id, std::vector<std::string>& keys) {
  if (id == "bpm" && songTempo()) songTempo()(117.45);   // the song's, not Gaia's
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
