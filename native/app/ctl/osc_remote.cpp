// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Fortuan on OSC (see osc_remote.h).
#include "ctl/osc_remote.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ctl/hub.h"
#include "frame/store.h"

namespace fn::ctl {

using osc::Msg;

namespace {
constexpr int kTracks = 128;       // of a very large song: the first ones
constexpr double kAgain = 1;        // seconds until what changed is said once more
constexpr double kHold = 0.4;      // a fader moved on the phone is not told back while it moves
bool cut(std::string& s, const char* head) {
  const size_t n = std::char_traits<char>::length(head);
  if (s.compare(0, n, head) != 0) return false;
  s.erase(0, n);
  return true;
}
// "12/volume" -> 12, "volume"; 0 = no number
int number(std::string& s) {
  size_t i = 0;
  int v = 0;
  while (i < s.size() && i < 6 && s[i] >= '0' && s[i] <= '9') v = v * 10 + (s[i++] - '0');
  if (!i || (i < s.size() && s[i] != '/')) return 0;
  s.erase(0, std::min(s.size(), i + 1));
  return v;
}
double part(double db) { return std::clamp((db + 60) / 60, 0.0, 1.0); }  // a level as 0..1: -60 dB to 0 dB
// addresses where only the last of many matters
bool glides(const std::string& a) {
  for (const char* e : {"/volume", "/pan", "/tempo", "/beat"})
    if (const size_t n = std::char_traits<char>::length(e); a.size() >= n && a.compare(a.size() - n, n, e) == 0) return true;
  return a.find("/send/") != std::string::npos || (a.rfind("/knob/", 0) == 0 && a.find('/', 6) == std::string::npos);
}
// what goes on by itself while the song plays: the next one is right again
bool running(const std::string& a) {
  return a == "/beat" || a == "/time" || a == "/count" || a == "/bar" || (a.size() > 6 && a.compare(a.size() - 6, 6, "/level") == 0);
}
bool same(const osc::Arg& a, const osc::Arg& b) { return a.isText == b.isText && a.text == b.text && std::fabs(a.num - b.num) < 1e-4; }
}  // namespace

const std::vector<std::pair<std::string, std::string>>& OscRemote::help() {
  static const std::vector<std::pair<std::string, std::string>> h = {
      {"/play  /stop  /toggle  /record", "Transport (1 = pressed)"},
      {"/loop  /metronome", "0 or 1"},
      {"/tempo", "Beats per minute"},
      {"/bar  /beat  /home", "Go to a bar (from 1), to a beat of the song (from 0), to the start"},
      {"/next  /prev", "Next or previous section or marker"},
      {"/part/1", "Play that part in Live, else go to that section"},
      {"/track/1/volume  pan  send/1", "0 to 1. Tracks count from 1"},
      {"/track/1/mute  solo  arm", "0 or 1"},
      {"/track/1/select", "Select track"},
      {"/master/volume", "0 to 1"},
      {"/knob/1  to  /knob/8", "Selected device, 0 to 1"},
      {"/device/next  /knobs/next", "Another device, next 8 knobs. Also prev"},
      {"/undo  /redo  /refresh", "Refresh: Fortuan sends everything once more"},
      {"Sent as well", "/count  /time  /section  /track/1/name  color  level  /master/level  /knob/1/name  text  /device"},
  };
  return h;
}

void OscRemote::define(frame::Prefs& p) {
  p.define("osc.on", frame::Json(false));
  p.define("osc.port", frame::Json(9000.0));
  p.define("osc.answers", frame::Json(9001.0));
  p.define("osc.sendTo", frame::Json(""));
  p.define("osc.allowed", frame::Json(""));  // "192.168.1.20 192.168.1.21"
}

OscRemote::OscRemote(Hub& hub, frame::Prefs& prefs, std::function<void()> wake) : fHub(hub), fPrefs(prefs), fWake(std::move(wake)) {
  define(prefs);
  const std::string t = prefs.text("osc.allowed");
  for (size_t i = 0; i < t.size();) {
    const size_t e = std::min(t.find(' ', i), t.size());
    uint32_t ip;
    if (osc::ipOf(t.substr(i, e - i), ip)) fDevs[ip] = Is::Always;
    i = e + 1;
  }
}
OscRemote::~OscRemote() {
  fHub.appPaint.erase(this);
  fPort.close();
}

int OscRemote::port() const { return std::clamp((int)fPrefs.number("osc.port"), 1024, 65535); }
int OscRemote::answers() const { return std::clamp((int)fPrefs.number("osc.answers"), 1024, 65535); }
std::string OscRemote::sendTo() const { return fPrefs.text("osc.sendTo"); }

void OscRemote::start() { if (fPrefs.flag("osc.on")) listen(); }
void OscRemote::setOn(bool on) {
  fPrefs.set("osc.on", on);
  if (on) {
    listen();
    if (!fPort.isOpen()) fPrefs.set("osc.on", false);
  } else {
    for (auto& [a, h] : fHeld) fHub.model().gestureEnd(h.second);
    fHeld.clear();
    fPort.close();
    fHub.appPaint.erase(this);
    fError.clear();
    fOuts.clear();
    for (auto it = fDevs.begin(); it != fDevs.end();) it = it->second == Is::Always ? std::next(it) : fDevs.erase(it);  // "Allow" was for this time
  }
  changed();
}
void OscRemote::listen() {
  fError.clear();
  if (!fPort.open(port(), fWake, fError)) { fHub.appPaint.erase(this); changed(); return; }
  fHub.appPaint[this] = [this] { fStale = true; soon(); };
  outs();
  changed();
}
void OscRemote::setPort(int p) {
  if (p == port()) return;
  fPrefs.set("osc.port", (double)p);
  if (on()) listen();
  changed();
}
void OscRemote::setAnswers(int p) {
  fPrefs.set("osc.answers", (double)p);
  if (on()) outs();
}

namespace {
std::string readPlaces(const std::string& t, std::vector<std::pair<uint32_t, int>>& r) {
  for (size_t i = 0; i < t.size();) {
    const size_t e = std::min(t.find_first_of(", ", i), t.size());
    const std::string one = t.substr(i, e - i);
    i = e + 1;
    if (one.empty()) continue;
    const size_t c = one.find(':');
    uint32_t ip;
    const int port = c == std::string::npos ? 0 : std::atoi(one.c_str() + c + 1);
    if (!osc::ipOf(one.substr(0, c), ip) || port < 1 || port > 65535) return "Write an address and a port, like 192.168.1.30:7000";
    if (!osc::nearby(ip)) return osc::ipText(ip) + " is not in your own network";
    r.push_back({ip, port});
  }
  return "";
}
}  // namespace
std::string OscRemote::setSendTo(const std::string& text) {
  std::vector<std::pair<uint32_t, int>> v;
  const std::string bad = readPlaces(text, v);
  if (!bad.empty()) return bad;
  fPrefs.set("osc.sendTo", text);
  if (on()) outs();
  return "";
}

void OscRemote::outs() {
  std::vector<std::pair<uint32_t, int>> want;
  std::set<uint32_t> heard;
  for (auto& [ip, is] : fDevs)
    if (is == Is::Allowed || is == Is::Always) { heard.insert(ip); want.push_back({ip, answers()}); }
  readPlaces(sendTo(), want);
  std::vector<Out> next;
  for (auto& [ip, port] : want) {
    if (next.size() >= 16 || std::any_of(next.begin(), next.end(), [&, ip = ip, port = port](const Out& o) { return o.ip == ip && o.port == port; })) continue;
    // a program on this computer could be Fortuan's own port: it would talk to itself
    if (port == this->port() && (ip >> 24 == 127 || osc::ipText(ip) == osc::ownAddress())) continue;
    auto was = std::find_if(fOuts.begin(), fOuts.end(), [&, ip = ip, port = port](const Out& o) { return o.ip == ip && o.port == port; });
    if (was != fOuts.end()) next.push_back(std::move(*was));
    else { Out o; o.ip = ip; o.port = port; next.push_back(std::move(o)); }
  }
  fOuts = std::move(next);
  fPort.allow(heard);
  fStale = true;
  soon();
}

void OscRemote::set(uint32_t ip, Is s) {
  if (s != Is::Allowed && s != Is::Always) letGo(ip);
  fDevs[ip] = s;
  std::string all;
  for (auto& [a, is] : fDevs) if (is == Is::Always) all += (all.empty() ? "" : " ") + osc::ipText(a);
  fPrefs.set("osc.allowed", all);
  if (on()) outs();
  changed();
}
void OscRemote::forget(uint32_t ip) {
  set(ip, Is::Blocked);
  fDevs.erase(ip);
  changed();
}
void OscRemote::letGo(uint32_t from) {
  for (auto it = fHeld.begin(); it != fHeld.end();)
    if (it->second.first == from) { fHub.model().gestureEnd(it->second.second); it = fHeld.erase(it); }
    else ++it;
}

// ---------------------------------------------------------------- what comes in
void OscRemote::pump() {
  if (!on()) return;
  std::set<uint32_t> strangers;
  const auto in = fPort.take(strangers);
  std::vector<std::pair<uint32_t, Msg>> all;
  for (auto& p : in) {
    const auto d = fDevs.find(p.from);
    if (d == fDevs.end() || (d->second != Is::Allowed && d->second != Is::Always)) continue;  // refused a moment ago
    for (auto& m : osc::parse((const uint8_t*)p.bytes.data(), p.bytes.size())) all.push_back({p.from, std::move(m)});
  }
  for (size_t i = 0; i < all.size(); ++i) {
    const auto& [from, m] = all[i];
    if (i + 1 < all.size() && all[i + 1].second.addr == m.addr && all[i + 1].first == from && glides(m.addr)) continue;  // a newer place of the same fader is here
    if (!apply(m, from)) continue;
    if (!m.args.empty() && !m.args[0].isText)
      for (Out& o : fOuts)
        if (o.ip == from) { o.sent[m.addr] = m.args[0]; o.hold[m.addr] = fHub.now() + kHold; }
  }
  if (!all.empty()) { fStale = true; soon(); }
  for (uint32_t ip : strangers) {
    if (fDevs.count(ip) || fDevs.size() >= 32) continue;
    fDevs[ip] = Is::Asks;
    changed();
    if (onAsk) onAsk(ip);
  }
}

bool OscRemote::turn(const std::string& id, double v) {
  Model& M = fHub.model();
  if (id.empty() || !M.param(id).valid()) return false;
  M.setParam(id, std::clamp(v, 0.0, 1.0));
  return true;
}

std::string OscRemote::idOf(const std::string& a) {
  std::string r = a;
  if (cut(r, "/track/")) {
    const int t = number(r) - 1;
    const auto ts = fHub.model().tracks();
    return t < 0 || t >= (int)ts.size() ? "" : r == "volume" ? "hd:" + ts[(size_t)t].id : r == "pan" ? "hp:" + ts[(size_t)t].id : "";
  }
  if (a == "/master/volume") return "ms";
  if (cut(r, "/knob/")) { const int k = number(r); if (k >= 1 && k <= 8 && r.empty()) return fHub.follow().resolve("@dev:" + std::to_string(k - 1)); }
  return "";
}

bool OscRemote::applyFor(const Msg& m, std::map<std::string, std::string>& held) {
  std::string a = m.addr;
  if (a.size() <= 2 || a.compare(a.size() - 2, 2, "/z") != 0) return apply(m);
  a.resize(a.size() - 2);
  if (auto h = held.find(a); h != held.end()) { fHub.model().gestureEnd(h->second); held.erase(h); }
  const std::string id = idOf(a);
  if (id.empty() || m.args.empty()) return false;
  if (m.args[0].num >= .5 && held.size() < 32) { fHub.model().gestureBegin(id); held[a] = id; }
  return true;
}

bool OscRemote::apply(const Msg& m, uint32_t from) {
  Model& M = fHub.model();
  Follow& F = fHub.follow();
  std::string a = m.addr;
  const bool has = !m.args.empty() && !m.args[0].isText;
  const double v = has ? m.args[0].num : 1;
  const bool press = v >= 0.5;  // a button sends 1, and 0 when it is let go: that does nothing

  // "/track/1/volume/z": a finger is on the fader (TouchOSC sends it): one undo step, and no automation against the hand
  if (a.size() > 2 && a.compare(a.size() - 2, 2, "/z") == 0) {
    a.resize(a.size() - 2);
    if (auto h = fHeld.find(a); h != fHeld.end()) { M.gestureEnd(h->second.second); fHeld.erase(h); }
    const std::string id = idOf(a);
    if (id.empty()) return false;
    if (press && fHeld.size() < 32) { M.gestureBegin(id); fHeld[a] = {from, id}; }
    return true;
  }

  if (a == "/play") { if (press && !M.playing()) M.play(); return true; }
  if (a == "/stop") { if (press) F.command("stop"); return true; }
  if (a == "/toggle") { if (press) F.command("play"); return true; }
  if (a == "/record") { if (press) M.record(); return true; }
  if (a == "/loop") { M.setLoop(has ? press : !M.loop()); return true; }
  if (a == "/metronome") { M.setMetronome(has ? press : !M.metronome()); return true; }
  if (a == "/tempo") { if (has) M.setBpm(std::clamp(v, 20.0, 999.0)); return true; }
  if (a == "/home") { if (press) M.setBeat(0); return true; }
  if (a == "/beat") { if (has) M.setBeat(std::clamp(v, 0.0, 1e6)); return true; }
  if (a == "/bar") {
    if (!has) return true;
    double b = 0;
    for (int k = 1, n = (int)std::clamp(v, 1.0, 9999.0); k < n; ++k) { const auto p = M.barAt(b + 1e-6); b = p.start + p.len; }
    M.setBeat(b);
    return true;
  }
  if (a == "/next" || a == "/prev") { if (press) M.runCommand(a == "/next" ? "transport.nextMark" : "transport.prevMark"); return true; }
  if (a == "/undo") { if (press) M.undo(); return true; }
  if (a == "/redo") { if (press) M.redo(); return true; }
  if (a == "/device/next" || a == "/device/prev") { if (press) F.command(a == "/device/next" ? "devNext" : "devPrev"); return true; }
  if (a == "/knobs/next" || a == "/knobs/prev") { if (press) F.command(a == "/knobs/next" ? "bankNext" : "bankPrev"); return true; }
  if (a == "/refresh") {
    for (Out& o : fOuts) if (o.ip == from) { o.sent.clear(); o.hold.clear(); o.again.clear(); o.againAt = -1; }
    fStale = true;
    soon();
    return true;
  }
  if (a == "/master/volume") return has && turn("ms", v);
  if (cut(a, "/knob/")) {
    const int k = number(a);
    return has && k >= 1 && k <= 8 && a.empty() && turn(F.resolve("@dev:" + std::to_string(k - 1)), v);
  }
  if (cut(a, "/part/")) {
    const int k = number(a) - 1;
    if (k < 0 || !a.empty()) return false;
    if (!press) return true;
    const CLive l = M.live();
    if (l.can && l.on) { if (k < (int)l.parts.size()) M.livePart(k); return true; }
    const auto s = M.sections();
    if (k < (int)s.size()) M.setBeat(s[(size_t)k].start);
    return true;
  }
  if (cut(a, "/track/")) return toTrack(a, m, from);
  return false;
}

bool OscRemote::toTrack(const std::string& rest, const Msg& m, uint32_t) {
  Model& M = fHub.model();
  std::string a = rest;
  const int t = number(a) - 1;
  const auto ts = M.tracks();
  if (t < 0 || t >= (int)ts.size()) return false;
  const CTrack& c = ts[(size_t)t];
  const bool has = !m.args.empty() && !m.args[0].isText;
  const double v = has ? m.args[0].num : 1;
  if (a == "volume" || a == "pan") return has && turn((a == "volume" ? "hd:" : "hp:") + c.id, v);
  if (a == "mute") { M.setMute(t, has ? v >= .5 : !c.mute); return true; }
  if (a == "solo") { M.setSolo(t, has ? v >= .5 : !c.solo); return true; }
  if (a == "arm") { if (!c.group) M.setArm(t, has ? v >= .5 : !c.arm); return true; }
  if (a == "select") { if (v >= .5) M.selectTrack(t); return true; }
  if (cut(a, "send/")) {
    const int k = number(a) - 1;
    const auto rs = M.returns();
    return has && a.empty() && k >= 0 && k < (int)rs.size() && turn("t:" + c.id + ":sd-" + rs[(size_t)k].first, v);
  }
  return false;
}

// ---------------------------------------------------------------- what goes out
void OscRemote::moment(std::vector<Msg>& r, int n) {
  Model& M = fHub.model();
  const bool playing = M.playing();
  const double b = std::max(0.0, M.beat());
  const Model::BarPos p = M.barAt(b + 1e-9);
  r.push_back({"/play", playing ? 1.0 : 0.0});
  r.push_back({"/bar", p.bar + 1.0});
  r.push_back({"/count", std::floor((b - p.start) / p.beat + 1e-6) + 1});
  r.push_back({"/beat", b});
  r.push_back({"/time", M.seconds(b)});
  const auto secs = M.sections();
  std::string name;
  int at = 0;
  for (size_t i = 0; i < secs.size(); ++i)
    if (b >= secs[i].start - 1e-6 && b < secs[i].start + secs[i].len - 1e-6) { name = secs[i].name; at = (int)i + 1; }
  r.push_back({"/section", name});
  r.push_back({"/section/number", (double)at});
  for (int i = 0; i < n; ++i) r.push_back({"/track/" + std::to_string(i + 1) + "/level", playing ? part(M.levelDb(i)) : 0.0});
  r.push_back({"/master/level", playing ? part(M.masterDb()) : 0.0});
}
void OscRemote::rest(std::vector<Msg>& r, int tracks) {
  Model& M = fHub.model();
  r.push_back({"/record", M.recording() ? 1.0 : 0.0});
  r.push_back({"/loop", M.loop() ? 1.0 : 0.0});
  r.push_back({"/metronome", M.metronome() ? 1.0 : 0.0});
  r.push_back({"/tempo", M.bpm()});
  r.push_back({"/tracks", (double)tracks});
  r.push_back({"/master/volume", std::max(0.0, M.place("ms"))});
  const auto d = fHub.follow().device();
  r.push_back({"/device", d.name()});
  for (int k = 0; k < 8; ++k) {
    const CParam q = k < (int)d.ids.size() ? M.param(d.ids[(size_t)k]) : CParam();
    const std::string h = "/knob/" + std::to_string(k + 1);
    r.push_back({h, q.norm});
    r.push_back({h + "/name", q.name});
    r.push_back({h + "/text", q.text});
  }
}
void OscRemote::strip(std::vector<Msg>& r, const std::vector<CTrack>& ts, const std::vector<std::pair<std::string, std::string>>& returns, int i, bool selected) {
  Model& M = fHub.model();
  const std::string h = "/track/" + std::to_string(i + 1) + "/";
  if (i >= (int)ts.size()) { r.push_back({h + "name", std::string()}); return; }  // it was deleted
  const CTrack& t = ts[(size_t)i];
  char c[8];
  std::snprintf(c, sizeof c, "#%06x", t.rgb & 0xffffffu);
  r.push_back({h + "name", t.name});
  r.push_back({h + "color", std::string(c)});
  r.push_back({h + "volume", std::max(0.0, M.place("hd:" + t.id))});
  r.push_back({h + "pan", std::max(0.0, M.place("hp:" + t.id))});
  r.push_back({h + "mute", t.mute ? 1.0 : 0.0});
  r.push_back({h + "solo", t.solo ? 1.0 : 0.0});
  r.push_back({h + "arm", t.arm ? 1.0 : 0.0});
  r.push_back({h + "select", selected ? 1.0 : 0.0});
  for (size_t k = 0; k < returns.size() && k < 8; ++k)
    if (const double s = M.place("t:" + t.id + ":sd-" + returns[k].first); s >= 0) r.push_back({h + "send/" + std::to_string(k + 1), s});
}

// UDP tells nobody when a message is lost, and a Mute that stays wrong on the phone is a trap: what changed goes out a second time,
// as it is now, a part at a time
void OscRemote::sayAgain(Out& o, double t) {
  std::vector<Msg> r;
  for (auto it = o.again.begin(); it != o.again.end() && r.size() < 200; it = o.again.erase(it))
    if (auto s = o.sent.find(*it); s != o.sent.end() && !o.hold.count(*it)) { Msg m(*it); m.args.push_back(s->second); r.push_back(std::move(m)); }
  for (const std::string& p : osc::bundles(r)) fPort.send(o.ip, o.port, p);
  o.againAt = o.again.empty() ? -1 : t + 0.033;
}
void OscRemote::ask(double due) {
  if (fDue >= 0 && fDue <= due) return;
  fDue = due;
  if (wakeAt) wakeAt(due);
}
void OscRemote::soon() { if (on() && !fOuts.empty()) ask(std::max(fHub.now(), fAt + 0.033)); }

void OscRemote::tick() {
  fDue = -1;
  if (!on() || fOuts.empty()) return;
  Model& M = fHub.model();
  const double t = fHub.now();
  fAt = t;
  const bool playing = M.playing();
  std::vector<Msg> now;
  moment(now, fCount);
  // The faders: a round over all tracks when something changed, and five times a second while automation may move them. Reading a
  // track takes time on a large song, so a round takes as many ticks as it needs, about a millisecond each, the selected track first.
  if (fStale || (playing && fLeft <= 0 && t - fAllAt >= 0.2)) {
    const auto ts = M.tracks();
    const int n = std::min(kTracks, (int)ts.size());
    fLeft = std::max(n, fCount);
    fCount = n;
    fAllAt = t;
    fStale = false;
    rest(now, (int)ts.size());
  }
  if (fLeft > 0) {
    const auto ts = M.tracks();
    const auto rs = M.returns();
    const int n = std::max(fCount, fLeft), sel = M.selectedTrack();
    if (sel >= 0 && sel < fCount) strip(now, ts, rs, sel, true);
    const auto from = std::chrono::steady_clock::now();
    do {
      fNext = fNext < n ? fNext : 0;
      strip(now, ts, rs, fNext, fNext == sel);
      ++fNext;
      --fLeft;
    } while (fLeft > 0 && std::chrono::steady_clock::now() - from < std::chrono::microseconds(1000));
    if (fLeft > 0) ask(t + 0.033);
  }
  double later = -1;
  for (Out& o : fOuts) {
    for (auto it = o.hold.begin(); it != o.hold.end();)
      if (it->second <= t) it = o.hold.erase(it);
      else { later = later < 0 ? it->second : std::min(later, it->second); ++it; }
    std::vector<Msg> news;
    for (const Msg& m : now) {
      if (o.hold.count(m.addr)) continue;
      auto [it, fresh] = o.sent.try_emplace(m.addr, m.args[0]);
      if (!fresh && same(it->second, m.args[0])) continue;
      it->second = m.args[0];
      news.push_back(m);
    }
    for (const std::string& p : osc::bundles(news)) fPort.send(o.ip, o.port, p);
    for (const Msg& m : news)
      if (!running(m.addr)) { o.again.insert(m.addr); if (o.againAt < 0) o.againAt = t + kAgain; }
    if (o.againAt >= 0 && o.againAt <= t + .002) sayAgain(o, t);
    if (o.againAt >= 0) ask(o.againAt);
  }
  if (playing) {  // the next count exactly, so that a light goes on with it
    const double b = M.beat();
    const Model::BarPos p = M.barAt(b + 1e-9);
    const double count = p.start + (std::floor((b - p.start) / p.beat + 1e-6) + 1) * p.beat;
    ask(t + std::clamp((count - b) * 60 / std::max(1.0, M.tempoNow()) + 0.002, 0.004, 0.05));
  }
  if (later >= 0) { fStale = true; ask(later + 0.001); }
}

}  // namespace fn::ctl
