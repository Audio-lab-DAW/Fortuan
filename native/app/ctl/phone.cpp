// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a phone as a controller (see phone.h).
#include "ctl/phone.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>

#include "ctl/hub.h"
#include "ctl/osc_remote.h"
#include "core/ui/resources.h"
#include "frame/json.h"
#include "frame/store.h"

namespace fn::ctl {

using frame::Json;
using osc::Msg;

namespace {
constexpr double kHold = .35, kFrame = 1. / 30, kShot = 1. / 12;  // kShot: the most often a picture is made
constexpr int kTracks = 64;
bool same(const osc::Arg& a, const osc::Arg& b) { return a.isText == b.isText && a.text == b.text && std::fabs(a.num - b.num) < 1e-4; }
std::string clean(const std::string& s, size_t most) {  // a phone's own words, shown on this screen: plain letters of one line
  std::string o;
  for (unsigned char c : s) if (o.size() < most && c >= 32 && c < 127) o += (char)c;
  return o;
}
bool secret(const std::string& s) { return s.size() == 32 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }
std::string makeSecret() {
  std::random_device r;
  std::string s;
  for (int i = 0; i < 4; ++i) { char b[9]; std::snprintf(b, sizeof b, "%08x", (unsigned)r()); s += b; }
  return s;
}
}  // namespace

void Phone::define(frame::Prefs& p) {
  p.define("phone.on", Json(false));
  p.define("phone.port", Json(4210.0));
  p.define("phone.allowed", Json(""));  // a list: [[secret, name], ...]
}

Phone::Phone(Hub& hub, OscRemote& osc, frame::Prefs& prefs, std::function<void()> wake) : fHub(hub), fOsc(osc), fPrefs(prefs), fWake(std::move(wake)) {
  define(prefs);
  const Json l = Json::parse(prefs.text("phone.allowed"));
  for (const Json& x : l.a) if (x.a.size() == 2 && secret(x.a[0].str())) { Dev d; d.name = clean(x.a[1].str(), 40); d.is = Is::Always; fDevs[x.a[0].str()] = d; }
}
Phone::~Phone() {
  fHub.appPaint.erase(this);
  for (auto& [id, c] : fCons) letGo(c);
  fPort.close();
}

int Phone::port() const { return std::clamp((int)fPrefs.number("phone.port"), 1024, 65535); }
std::string Phone::address() const { const std::string a = osc::ownAddress(); return a.empty() ? a : "http://" + a + ":" + std::to_string(port()); }
std::string Phone::cableAddress() const { return "http://localhost:" + std::to_string(port()); }

void Phone::start() { if (fPrefs.flag("phone.on")) setOn(true); }
void Phone::setOn(bool on) {
  fError.clear();
  if (on) {
    const res::Blob* page = res::find("phone/page.html");
    if (fPort.open(port(), page ? std::string((const char*)page->data, page->size) : std::string(), fWake, fError)) fHub.appPaint[this] = [this] { fStale = true; soon(); };
    else on = false;
  }
  fPrefs.set("phone.on", on);
  if (!on) {
    fHub.appPaint.erase(this);
    for (auto& [id, c] : fCons) letGo(c);
    fCons.clear();
    fPort.close();
    mouseOff();
    for (auto it = fDevs.begin(); it != fDevs.end();) { it->second.here = 0; it = it->second.is == Is::Always ? std::next(it) : fDevs.erase(it); }
  }
  changed();
}
void Phone::setPort(int p) {
  if (p == port()) return;
  const bool was = on();
  if (was) setOn(false);
  fPrefs.set("phone.port", (double)p);
  if (was) setOn(true);
  changed();
}

void Phone::keep() {
  Json l = Json::array();
  for (auto& [id, d] : fDevs) if (d.is == Is::Always) { Json x = Json::array(); x.push(id); x.push(d.name); l.push(x); }
  fPrefs.set("phone.allowed", l.a.empty() ? std::string() : l.dump());
}
void Phone::set(const std::string& id, Is s) {
  const auto d = fDevs.find(id);
  if (d == fDevs.end()) return;
  d->second.is = s;
  keep();
  for (auto& [n, c] : fCons) {
    if (c.dev != id) continue;
    if (!allowed(c)) letGo(c);
    c.sent.clear();
    c.all = true;
    Json j = Json::object();
    j.set(allowed(c) ? "ok" : s == Is::Blocked ? "no" : "ask", allowed(c) || s == Is::Blocked ? Json(1) : Json(d->second.code));
    tell(n, j);
  }
  fStale = true;
  soon();
  changed();
}
void Phone::forget(const std::string& id) {
  set(id, Is::Blocked);
  for (auto& [n, c] : fCons) if (c.dev == id) fPort.hangUp(n);
  fDevs.erase(id);
  keep();
  changed();
}
bool Phone::allowed(const Con& c) const {
  const auto d = fDevs.find(c.dev);
  return d != fDevs.end() && (d->second.is == Is::Allowed || d->second.is == Is::Always);
}
bool Phone::any() const { return std::any_of(fCons.begin(), fCons.end(), [this](auto& c) { return allowed(c.second); }); }

void Phone::tell(int id, const Json& j) { fPort.send(id, j.dump()); }

void Phone::letGo(Con& c) {  // a phone that goes away holds nothing
  Model& M = fHub.model();
  for (auto& [a, p] : c.held) M.gestureEnd(p);
  c.held.clear();
  for (auto& [f, k] : c.keys) M.note(k.first, false, k.second, 0);
  c.keys.clear();
}

void Phone::hello(int id, Con& c, const Json& j) {
  if (!c.dev.empty()) return;
  std::string key = j.get("key");
  if (!secret(key) || !fDevs.count(key)) {  // new here: it gets a secret of ours, never one it chose
    if (fDevs.size() >= 32) {
      const auto old = std::find_if(fDevs.begin(), fDevs.end(), [](auto& d) { return !d.second.here && d.second.is != Is::Always; });
      if (old == fDevs.end()) { fPort.hangUp(id); return; }
      fDevs.erase(old);
    }
    key = makeSecret();
    Dev d;
    d.name = clean(j.get("name", "Phone"), 40);
    if (d.name.empty()) d.name = "Phone";
    char b[8];
    std::snprintf(b, sizeof b, "%04u", (unsigned)std::random_device{}() % 10000);
    d.code = b;
    fDevs[key] = d;
    Json k = Json::object();
    k.set("key", key);
    tell(id, k);
  }
  Dev& d = fDevs[key];
  c.dev = key;
  ++d.here;
  Json a = Json::object();
  if (allowed(c)) a.set("ok", 1); else if (d.is == Is::Blocked) a.set("no", 1); else a.set("ask", d.code);
  tell(id, a);
  if (d.is == Is::Asks && onAsk) onAsk(key);
  fStale = true;
  soon();
  changed();
}

void Phone::text(int id, Con& c, const std::string& s) {
  bool ok = false;
  const Json j = Json::parse(s, &ok);
  if (!ok) return;
  if (j.type == Json::Obj) { hello(id, c, j); return; }
  if (!allowed(c) || j.a.empty() || j.a[0].type != Json::Str) return;
  Model& M = fHub.model();
  const std::string& a = j.a[0].s;
  auto n = [&](size_t i, double d = 0) { const double v = i < j.a.size() ? j.a[i].num(d) : d; return std::isfinite(v) ? v : d; };
  if (a == "/key") {  // finger, pitch, how hard (0 = up)
    const int f = (int)std::clamp(n(1), 0., 1000.), p = (int)std::clamp(n(2), 0., 127.);
    if (const auto k = c.keys.find(f); k != c.keys.end()) { M.note(k->second.first, false, k->second.second, 0); c.keys.erase(k); }
    const int t = M.selectedTrack();
    if (n(3) > 0 && t >= 0 && c.keys.size() < 16) { M.note(t, true, p, (float)std::clamp(n(3), 0., 1.)); c.keys[f] = {t, p}; }
  } else if (a == "/bend") { if (const int t = M.selectedTrack(); t >= 0) M.bend(t, (float)std::clamp(n(1), -1., 1.)); }
  else if (a == "/wheel") { if (const int t = M.selectedTrack(); t >= 0) M.cc(t, 1, (float)std::clamp(n(1), 0., 1.)); }
  else if (a == "/window") { c.window = n(1) >= .5; c.wantShot = c.window; c.shot = 0; fShotGap = kShot; c.wide = (int)std::clamp(n(2, 900), 200., 2000.); if (c.window) ask(fHub.now()); }
  else if (a == "/seen") { c.wantShot = c.window; if (c.window) ask(std::max(fHub.now(), fShotAt + fShotGap)); }
  else if (a == "/touch") { fShotGap = kShot; if (c.window) ask(std::max(fHub.now(), fShotAt + kShot)); if (c.window && touch) touch((int)std::clamp(n(1), 0., 3.), (float)std::clamp(n(2), 0., 1.), (float)std::clamp(n(3), 0., 1.), (float)std::clamp(n(4), -500., 500.)); }
  else if (a == "/mouse/back") { if (fMouse == id) { mouseOff(); if (onMouseBack) onMouseBack(); } }
  else {
    Msg m(a);
    if (j.a.size() > 1 && j.a[1].type == Json::Num) m.args.push_back({n(1), {}, false});
    if (!fOsc.applyFor(m, c.held)) return;
    if (!m.args.empty()) { c.sent[a] = m.args[0]; c.hold[a] = fHub.now() + kHold; }
    fStale = true;
    soon();
  }
}

void Phone::pump() {
  if (!on()) return;
  for (web::Port::Event& e : fPort.take()) {
    if (e.kind == web::Port::Event::Opened) { fCons[e.id]; continue; }
    const auto it = fCons.find(e.id);
    if (it == fCons.end()) continue;
    if (e.kind == web::Port::Event::Text) { text(e.id, it->second, e.text); continue; }
    letGo(it->second);
    if (fMouse == e.id) { mouseOff(); if (onMouseBack) onMouseBack(); }
    if (const auto d = fDevs.find(it->second.dev); d != fDevs.end()) {
      --d->second.here;
      if (!d->second.here && d->second.is == Is::Asks) fDevs.erase(d);  // it asked and went away
    }
    fCons.erase(it);
    changed();
  }
}

void Phone::ask(double due) {
  if (fDue >= 0 && fDue <= due) return;
  fDue = due;
  if (wakeAt) wakeAt(due);
}
void Phone::soon() { if (on() && any()) ask(std::max(fHub.now(), fAt + kFrame)); }

void Phone::state(std::vector<Msg>& r) {
  Model& M = fHub.model();
  const auto ts = M.tracks();
  const auto rs = M.returns();
  const int sel = M.selectedTrack(), n = std::min(kTracks, (int)ts.size());
  fOsc.moment(r, n);
  fOsc.rest(r, (int)ts.size());
  for (int i = 0; i < n; ++i) fOsc.strip(r, ts, rs, i, i == sel);
  const auto d = fHub.follow().device();
  r.push_back({"/bank", d.bank + 1.0});
  r.push_back({"/banks", (double)d.banks});
  r.push_back({"/selected", sel + 1.0});
  std::string scale;
  for (int s : M.scale()) scale += (scale.empty() ? "" : ",") + std::to_string(s);
  r.push_back({"/scale", scale});
  r.push_back({"/root", (double)M.keyRoot()});
  std::string pads;  // a drum kit: the names and colours of its 16
  if (sel >= 0 && sel < (int)ts.size() && ts[(size_t)sel].drum)
    for (const CDrumPad& p : M.drumPads(sel)) { char c[8]; std::snprintf(c, sizeof c, "%06x", p.rgb & 0xffffffu); pads += (pads.empty() ? "" : "\n") + std::string(c) + (p.empty ? "" : p.name); }
  r.push_back({"/pads", pads});
}

void Phone::picture(int id, Con& c) {
  if (!shoot || fPort.waiting(id) > 0) return;  // the last one is still on its way
  const auto t0 = std::chrono::steady_clock::now();
  const Shot s = shoot(c.wide);
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  fShotGap = std::clamp(took * 10, kShot, 1.);  // at most a tenth of this thread's time
  const size_t h = std::hash<std::string>{}(s.jpeg);
  if (h == c.shot) { fShotGap = std::max(fShotGap, .25); return; }  // nothing moves: look less often
  c.shot = h;
  c.wantShot = false;
  Json j = Json::object(), w = Json::object();
  w.set("name", s.name).set("w", s.w).set("h", s.h);
  j.set("shot", w);
  tell(id, j);
  if (!s.jpeg.empty()) fPort.send(id, s.jpeg, true);
}

void Phone::tick() {
  fDue = -1;
  if (!on() || !any()) return;
  const double t = fHub.now();
  Model& M = fHub.model();
  std::vector<Msg> now;
  if (t - fAt >= kFrame - .002) {
    fAt = t;
    if (fStale) state(now); else fOsc.moment(now, std::min(kTracks, (int)M.tracks().size()));
    fStale = false;
  }
  double later = -1;
  bool windows = false, shotNow = false;
  for (auto& [id, c] : fCons) {
    if (!allowed(c)) continue;
    if (c.all && !now.empty()) { std::vector<Msg> every; state(every); c.all = false; now = std::move(every); }
    for (auto it = c.hold.begin(); it != c.hold.end();)
      if (it->second <= t) it = c.hold.erase(it);
      else { later = later < 0 ? it->second : std::min(later, it->second); ++it; }
    Json v = Json::object();
    for (const Msg& m : now) {
      if (c.hold.count(m.addr) || c.held.count(m.addr)) continue;
      auto [it, fresh] = c.sent.try_emplace(m.addr, m.args[0]);
      if (!fresh && same(it->second, m.args[0])) continue;
      it->second = m.args[0];
      v.o.emplace_back(m.addr, m.args[0].isText ? Json(m.args[0].text) : Json(std::round(m.args[0].num * 1e4) / 1e4));
    }
    if (!v.o.empty()) { Json j = Json::object(); j.set("v", v); tell(id, j); }
    if (c.window) { windows = true; if (c.wantShot && t - fShotAt >= fShotGap - .002) { shotNow = true; picture(id, c); } }
  }
  if (shotNow) fShotAt = t;
  if (windows) ask(std::max(t + .01, fShotAt + fShotGap));              // only while a phone looks at a window
  if (M.playing()) ask(t + kFrame);
  if (later >= 0) { fStale = true; ask(later + .001); }
}

// ---------------------------------------------------------------- the computer's mouse
bool Phone::mouse(double dx, double dy, int button, int edge, double at) {
  if (!fMouse || !fCons.count(fMouse) || !allowed(fCons[fMouse])) {
    fMouse = 0;
    for (auto& [id, c] : fCons) if (allowed(c)) { fMouse = id; break; }
    if (!fMouse) return false;
  }
  Json m = Json::array(), j = Json::object();
  m.push(std::round(dx * 10) / 10);
  m.push(std::round(dy * 10) / 10);
  m.push(button);
  if (edge >= 0) { m.push(edge); m.push(at); }
  j.set("mouse", m);
  tell(fMouse, j);
  return true;
}
void Phone::mouseWheel(double dy) {
  if (!fMouse) return;
  Json j = Json::object();
  j.set("wheel", dy);
  tell(fMouse, j);
}
void Phone::mouseOff() {
  if (!fMouse) return;
  Json j = Json::object();
  j.set("mouse", 0);
  tell(fMouse, j);
  fMouse = 0;
}

}  // namespace fn::ctl
