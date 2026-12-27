// Fortuan Native: room correction, the places and the measuring (core/room_fix.h).
#include "core/room_fix.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/sound_page.h"
#include "frame/frame.h"
#include "frame/json.h"
#include "song/engine.h"

namespace fn {
using frame::Json;
namespace {
constexpr double kRate = 48000;  // the bells are worked out for this rate; the engine makes them for the one it runs at
std::string file(AppCore& a) { return a.host().settingsDir() + "/rooms.json"; }
std::string num(double v, int places) { char t[40]; std::snprintf(t, sizeof t, "%.*f", places, v); return t; }
std::vector<double> list(const Json* j) {
  std::vector<double> v;
  if (j) for (const Json& x : j->a) v.push_back(x.num());
  return v;
}
Json listJson(const std::vector<double>& v) {
  Json j = Json::array();
  for (double x : v) j.push(std::round(x * 10) / 10);
  return j;
}
}  // namespace

RoomFix::RoomFix(AppCore& app) : fA(app) {
  load();
  frame::CommandDef d;
  d.id = "room.correct";
  d.title = "Room correction";
  d.group = "Live";
  d.keywords = "room measure microphone speakers venue acoustics equalizer calibrate sound check stage";
  d.run = [this] { openRoomWindow(fA); };
  fA.frame().cmds.add(std::move(d));
}

void RoomFix::load() {
  std::string text;
  if (!frame::readFile(file(fA), &text)) return;
  const Json j = Json::parse(text);
  if (const Json* L = j.find("places"))
    for (const Json& q : L->a) {
      RoomPlace p;
      p.name = q.get("name", "Room");
      p.output = q.get("output");
      p.target = std::clamp((int)q.getNum("target", 1), 0, 2);
      p.amount = std::clamp(q.getNum("amount", 1), 0.0, 1.0);
      if (const Json* S = q.find("spots"))
        for (const Json& s : S->a) {
          al::room::Spot x;
          x.fault = al::room::Fault::none;
          x.db = list(s.find("db"));
          x.clean = list(s.find("clean"));
          if (x.db.size() == (size_t)al::room::kPoints && x.clean.size() == x.db.size()) p.spots.push_back(std::move(x));
        }
      refit(p);
      if (p.fit.ok) fPlaces.push_back(std::move(p));
    }
  fNow = std::min((int)fPlaces.size() - 1, std::max(0, (int)j.getNum("now")));
}

void RoomFix::save() const {
  Json j = Json::object(), L = Json::array();
  for (const RoomPlace& p : fPlaces) {
    Json q = Json::object(), S = Json::array();
    for (const al::room::Spot& s : p.spots) {
      Json x = Json::object();
      x.set("db", listJson(s.db)).set("clean", listJson(s.clean));
      S.push(std::move(x));
    }
    q.set("name", p.name).set("output", p.output).set("target", p.target).set("amount", p.amount).set("spots", std::move(S));
    L.push(std::move(q));
  }
  j.set("now", std::max(0, fNow)).set("places", std::move(L));
  frame::writeFileAtomic(file(fA), j.dump());
}

void RoomFix::refit(RoomPlace& p) const {
  al::room::Options o;
  o.bass = p.target == 0 ? 0 : p.target == 1 ? 3 : 6;
  o.tilt = p.target == 0 ? 0 : -0.6;
  p.fit = al::room::fit(p.spots, kRate, o);
}

void RoomFix::changed() {
  apply();
  if (onChanged) onChanged();
}

bool RoomFix::on() const { return fA.frame().prefs.flag("room.on"); }
void RoomFix::setOn(bool on) { fA.frame().prefs.set("room.on", Json(on)); }  // its observer calls apply()

std::string RoomFix::why() const {
  if (!on() || !place()) return {};
  if (fA.frame().prefs.flag("audio.bitPerfect")) return "Off while Bit-perfect is on";
  const std::string out = fA.sound() ? fA.sound()->volume().name : std::string();
  if (!place()->output.empty() && out != place()->output) return "Only for " + place()->output;
  return {};
}

void RoomFix::apply(bool again) {
  std::string l = kNone;
  if (const RoomPlace* p = place(); p && on() && why().empty() && p->amount > 0 && !p->fit.bells.empty()) {
    l.clear();
    for (const al::room::Bell& b : p->fit.bells) l += (l.empty() ? "[" : ",[") + num(b.hz, 1) + "," + num(b.db * p->amount, 2) + "," + num(b.q, 3) + "]";
    l = "\"bells\":\"[" + l + "]\",\"trim\":" + num(std::max(-24.0, p->fit.trim * p->amount), 2);
  }
  if (l == fSent && !again) return;
  if (l == kNone && fSent.empty()) return;  // it never had one
  fSent = l;
  fA.arrangement()->engine().send("{\"cmd\":\"roomeq\"" + (l == kNone ? std::string() : "," + l) + "}", nullptr);
}

void RoomFix::pick(int i) {
  if (i < 0 || i >= (int)fPlaces.size()) return;
  fNow = i;
  save();
  changed();
}
void RoomFix::rename(const std::string& name) {
  if (fNow < 0 || name.empty()) return;
  fPlaces[(size_t)fNow].name = name;
  save();
  changed();
}
void RoomFix::remove() {
  if (fNow < 0) return;
  fPlaces.erase(fPlaces.begin() + fNow);
  fNow = std::min(fNow, (int)fPlaces.size() - 1);
  save();
  changed();
}
void RoomFix::setTarget(int t) {
  if (fNow < 0) return;
  RoomPlace& p = fPlaces[(size_t)fNow];
  p.target = std::clamp(t, 0, 2);
  refit(p);
  save();
  changed();
}
void RoomFix::setAmount(double a, bool keep) {
  if (fNow < 0) return;
  fPlaces[(size_t)fNow].amount = std::clamp(a, 0.0, 1.0);
  if (keep) save();
  changed();
}

void RoomFix::begin() {
  stop();
  fNew.clear();
  fTrouble.clear();
  changed();
}

void RoomFix::sweep() {
  if (fSweeping || (int)fNew.size() >= kMostSpots) return;
  fTrouble.clear();
  ui::ArrangeScreen& arr = *fA.arrangement();
  auto fail = [this](const std::string& s) { fSweeping = false; fTrouble = s; changed(); };
  if (arr.playing()) { fail("Stop song first"); return; }  // never into a show by itself
  if (arr.engine().microphone(true) < 0) { fail("This computer does not let Fortuan use the microphone"); return; }
  const std::string out = fA.sound() ? fA.sound()->volume().name : std::string();
  if (fNew.empty()) fNewOut = out;
  else if (out != fNewOut) { fNew.clear(); fail("Output changed: start again"); return; }
  if (fA.sound() && fA.sound()->tone()) fA.sound()->toneOn(false);
  const auto& p = fA.frame().prefs;
  const std::string in = p.text("audio.input"), ch = p.text("audio.inputChannels");
  fSweeping = true;
  std::string l = "{\"cmd\":\"roomsweep\",\"db\":" + num(level, 0) + ",\"ch\":" + std::to_string(std::max(0, std::atoi(ch.c_str()) - 1));
  if (!in.empty()) l += ",\"uid\":" + Json(in).dump();
  arr.engine().send(l + "}", [this, fail](const std::string& a) {
    bool ok = false;
    const Json j = Json::parse(a, &ok);
    if (ok && j.find("ok") && j.find("ok")->boolean()) return;  // what it heard comes as an event
    fail("Not measured: " + (ok ? j.get("error", "the engine did not answer") : std::string("the engine did not answer")));
  });
  changed();
}

void RoomFix::stop() {
  if (!fSweeping) return;
  fSweeping = false;
  fA.arrangement()->engine().send("{\"cmd\":\"roomstop\"}", nullptr);
  changed();
}

void RoomFix::event(const Json& j) {
  if (!fSweeping) return;  // it was stopped meanwhile
  fSweeping = false;
  al::room::Spot s;
  s.db = list(j.find("db"));
  s.clean = list(j.find("clean"));
  const std::string fault = j.get("fault");
  if (j.find("ok") && j.find("ok")->boolean() && s.db.size() == (size_t)al::room::kPoints && s.clean.size() == s.db.size()) {
    s.fault = al::room::Fault::none;
    fNew.push_back(std::move(s));
  } else if (fault == "clipped") fTrouble = "Too loud for the microphone. Turn its input down";
  else if (fault == "quiet") fTrouble = "Too much noise. Play it louder, or wait until it is quiet";
  else fTrouble = "Nothing heard. Check microphone";
  if ((int)fNew.size() == kMostSpots) finish();
  else changed();
}

bool RoomFix::finish() {
  RoomPlace p;
  p.spots = std::move(fNew);
  fNew.clear();
  refit(p);
  if (!p.fit.ok) { changed(); return false; }
  p.output = fNewOut;
  for (int n = 1;; ++n) {
    p.name = "Room " + std::to_string(n);
    if (std::none_of(fPlaces.begin(), fPlaces.end(), [&](const RoomPlace& o) { return o.name == p.name; })) break;
  }
  fPlaces.push_back(std::move(p));
  fNow = (int)fPlaces.size() - 1;
  save();
  setOn(true);
  changed();
  return true;
}

}  // namespace fn
