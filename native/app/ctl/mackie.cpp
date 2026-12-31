// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Mackie Control and HUI (see mackie.h). Bytes: the Mackie Control part of the Logic Pro Control Surfaces guide and the
// HUI protocol notes the old app used; meters, colours and the start of the older Logic Control as in Ardour's open source
// surface code. To be confirmed on real surfaces.
#include "ctl/mackie.h"

#include <algorithm>
#include <cmath>
#include <regex>

namespace fn::ctl {

namespace {
// Mackie button notes
const std::map<int, std::pair<std::string, int>>& notes() {
  static const std::map<int, std::pair<std::string, int>> m = [] {
    std::map<int, std::pair<std::string, int>> r;
    for (int i = 0; i < 8; ++i) {
      r[i] = {"rec", i};
      r[8 + i] = {"solo", i};
      r[16 + i] = {"mute", i};
      r[24 + i] = {"sel", i};
      r[32 + i] = {"push", i};
    }
    for (int i = 0; i < 9; ++i) r[104 + i] = {"touch", i};
    for (int i = 0; i < 8; ++i) r[54 + i] = {"f", i};
    const std::pair<int, const char*> one[] = {{40, "track"}, {41, "send"}, {42, "pan"}, {43, "plug"}, {44, "eq"}, {45, "inst"}, {50, "flip"}, {51, "mixer"},
                                               {52, "levels"}, {53, "clock"}, {74, "read"}, {75, "write"}, {77, "touchauto"}, {78, "latch"},
                                               {84, "marker"}, {90, "unsolo"}, {100, "zoom"}, {101, "scrub"}, {102, "footA"}, {103, "record"}, {46, "bankL"}, {47, "bankR"}, {48, "chL"}, {49, "chR"}, {70, "shift"},
                                               {80, "save"}, {81, "undo"}, {86, "cycle"}, {89, "click"}, {91, "rew"}, {92, "ff"}, {93, "stop"},
                                               {94, "play"}, {95, "record"}, {96, "up"}, {97, "down"}, {98, "left"}, {99, "right"}};
    for (auto& [n, k] : one) r[n] = {k, 0};
    return r;
  }();
  return m;
}
// HUI: zone and port of a button
std::string huiButton(int zone, int port) {
  static const char* strip[8] = {"touch", "sel", "mute", "solo", "", "push", "", "rec"};
  static const std::map<int, std::vector<const char*>> zones = {{0x0A, {"chL", "bankL", "chR", "bankR"}},
                                                                {0x09, {"mixer", "", "", "marker"}},
                                                                {0x0B, {"", "", "pan", "send4", "send3", "send2", "send1", "send0"}},
                                                                {0x18, {"", "latch", "read", "read", "write", "touchauto"}},
                                                                {0x1B, {"f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7"}},
                                                                {0x0E, {"", "rew", "ff", "stop", "play", "record"}},
                                                                {0x0F, {"home", "end", "", "cycle"}},
                                                                {0x0D, {"down", "left", "", "right", "up", "scrub"}},
                                                                {0x08, {"", "shift", "", "undo", "", "", "", "save"}}};
  if (zone < 8) return port < 8 ? strip[port] : "";
  auto z = zones.find(zone);
  return z != zones.end() && port < (int)z->second.size() ? z->second[port] : "";
}
std::string ascii(const std::string& s) {  // the displays know plain letters only
  std::string r;
  for (size_t i = 0; i < s.size(); ++i) {
    const unsigned char c = (unsigned char)s[i];
    if (c < 0x80) r += c >= 0x20 && c < 0x7F ? (char)c : '?';
    else if (c >= 0xC0) r += '?';
  }
  return r;
}
std::string cell(const std::string& s, size_t w) {
  std::string r = ascii(s).substr(0, w);
  r.resize(w, ' ');
  return r;
}
int segment(char c, bool dot) { return ((c >= 0x40 ? c - 0x40 : c) & 0x3F) | (dot ? 0x40 : 0); }
std::string digits(int v, int n, char fill) {
  std::string s = std::to_string(v);
  if ((int)s.size() > n) s = s.substr(s.size() - n);
  return std::string(n - s.size(), fill) + s;
}
}  // namespace

std::string mackieByName(const std::string& n) {
  static const std::regex hui("\\bhui\\b", std::regex::icase),
      mcu("mackie\\s*control|\\bmcu\\b|x-?touch(?!\\s*mini)|qcon|platform\\s*[mx]", std::regex::icase);
  if (std::regex_search(n, hui)) return "hui";
  return std::regex_search(n, mcu) ? "mcu" : "";
}

Mackie::Mackie(Hub& hub, const std::string& name, bool hui, Send send)
    : fHub(hub), fM(hub.model()), fSend(std::move(send)), fHui(hui),
      fExt(std::regex_search(name, std::regex("\\b(ext|xt)\\b|extender", std::regex::icase))) {
  std::fill(std::begin(fFader), std::end(fFader), -1);
  std::fill(std::begin(fMeter), std::end(fMeter), 0);
  std::fill(std::begin(fOver), std::end(fOver), -1.0);
  fColours = !hui && std::regex_search(name, std::regex("x-?touch", std::regex::icase));  // its displays have a light in 7 colours
  fId = fExt ? 0x15 : 0x14;
}

void Mackie::sayAgain() {
  if (!fOn) return;
  fOut.clear();
  fText.clear();
  std::fill(std::begin(fFader), std::end(fFader), -1);
  soon();
}

void Mackie::attach() {
  fOn = true;
  if (fHui) { out({0x90, 0, 0}); fPingAt = fHub.now() + 1; }
  paint();
}

void Mackie::detach() {
  if (!fOn) return;
  fOn = false;
  for (auto& [i, id] : fTouch) if (!id.empty()) fM.gestureEnd(id);  // unplugged under the hand
  fTouch.clear();
  for (int i = 0; i < 8; ++i) {
    if (fMeter[i] && fHui) for (int side = 0; side < 2; ++side) out({0xA0, (uint8_t)i, (uint8_t)(side << 4)});
    else if (fMeter[i] || fOver[i] >= 0) { out({0xD0, (uint8_t)(i << 4)}); out({0xD0, (uint8_t)(i << 4 | 15)}); }
    fMeter[i] = 0;
    fOver[i] = -1;
  }
  const std::string blank(56, ' ');
  if (fHui) {
    for (auto& [k, v] : fOut)
      if (k[0] == 'z' && v) { const int z = std::atoi(k.c_str() + 1), p = std::atoi(k.c_str() + k.find(':') + 1); out({0xB0, 0x0C, (uint8_t)z}); out({0xB0, 0x2C, (uint8_t)p}); }
      else if (k[0] == 'r') out({0xB0, (uint8_t)(0x10 + std::atoi(k.c_str() + 1)), 0});
    for (int i = 0; i < 8; ++i) text("s" + std::to_string(i), blank.substr(0, 4), {0xF0, 0, 0, 0x66, 5, 0, 0x10, (uint8_t)i});
    for (int i = 0; i < 8; ++i) text("m" + std::to_string(i), blank.substr(0, 10), {0xF0, 0, 0, 0x66, 5, 0, 0x12, (uint8_t)i});
  } else {
    for (int l = 0; l < 2; ++l) text("l" + std::to_string(l), blank, {0xF0, 0, 0, 0x66, fId, 0x12, (uint8_t)(l * 56)});
    for (auto& [k, v] : fOut) {
      const int n = std::atoi(k.c_str() + 1);
      if (k[0] == 'n' && v) out({0x90, (uint8_t)n, 0});
      else if (k[0] == 'r') out({0xB0, (uint8_t)(0x30 + n), 0});
      else if (k[0] == 't') out({0xB0, (uint8_t)(0x40 + n), 0x20});
    }
  }
  fOut.clear();
  fText.clear();
}

// ---------------------------------------------------------------- what it shows
int Mackie::track(int strip) {
  const int n = (int)tracks().size();
  fHub.desk.first = std::clamp(fHub.desk.first, 0, std::max(0, n - 1));
  const int i = fHub.desk.first + (fExt ? 8 : 0) + strip;
  return i < n ? i : -1;
}

// the equalizer, the instrument or the track itself, whatever device the arrows stand on
std::vector<std::string> Mackie::deviceKnobs() {
  const std::string& k = fHub.desk.knobs;
  const int sel = fM.selectedTrack();
  if (sel < 0 || sel >= (int)fM.tracks().size()) return {};
  for (const CDevice& d : fM.devices(sel)) {
    if (d.track) { if (k == "track") return d.params; continue; }
    if (k == "inst") return fM.tracks()[(size_t)sel].inst ? d.params : std::vector<std::string>();  // the first one on a track that plays notes
    if (k == "eq" && std::regex_search(d.name, std::regex("\\bEQ\\b"))) return d.params;
  }
  return {};
}

const std::vector<CTrack>& Mackie::tracks() {
  if (!fDrawing) fTracks = fM.tracks();
  return fTracks;
}

std::vector<std::string> Mackie::slots() {
  std::vector<std::string> r(8);
  const Hub::Desk& k = fHub.desk;
  if (!fHui && !fExt && k.knobs != "pan" && k.knobs != "send") {
    const std::vector<std::string> ids = k.knobs == "plug" ? fHub.follow().device().ids : deviceKnobs();
    const size_t from = k.knobs == "plug" ? 0 : (size_t)k.page * 8;
    for (size_t i = 0; i < 8 && from + i < ids.size(); ++i) r[i] = ids[from + i];
    return r;
  }
  const auto rs = k.knobs == "send" ? fM.returns() : std::vector<std::pair<std::string, std::string>>();
  for (int i = 0; i < 8; ++i) {
    const int t = track(i);
    if (t < 0) continue;
    const std::string& id = tracks()[(size_t)t].id;
    if (k.knobs != "send") r[(size_t)i] = "hp:" + id;
    else if (k.send < (int)rs.size() && rs[(size_t)k.send].first != id) r[(size_t)i] = "t:" + id + ":sd-" + rs[(size_t)k.send].first;  // a return does not go to itself
  }
  return r;
}

// a button of the assignment row. Pressed again: the next send, or the next 8 knobs
void Mackie::assign(const std::string& to) {
  Hub::Desk& k = fHub.desk;
  const bool again = k.knobs == to;
  k.knobs = to;
  k.page = again ? k.page + 1 : 0;
  std::string say;
  if (to == "pan") say = "pan";
  else if (to == "send") {
    const auto rs = fM.returns();
    k.send = rs.empty() ? 0 : again ? (k.send + 1) % (int)rs.size() : std::min(k.send, (int)rs.size() - 1);
    say = rs.empty() ? "sends (this song has no return track)" : "send to " + rs[(size_t)k.send].second;
  } else if (to == "plug") {
    Follow& f = fHub.follow();
    if (again) {
      const auto d = f.device();
      if (d.banks > 1 && d.bank + 1 < d.banks) f.command("bankNext");  // it says so itself
      else for (int i = 0; i < d.bank; ++i) f.command("bankPrev");
      return;
    }
    say = "selected device (" + (f.device().name().empty() ? "none" : f.device().name()) + ")";
  } else {
    const int n = (int)deviceKnobs().size();
    if (k.page * 8 >= n) k.page = 0;
    const std::string what = to == "eq" ? "equalizer" : to == "inst" ? "instrument" : "controls";
    say = what + " of selected track" + (n ? ", " + std::to_string(k.page * 8 + 1) + " to " + std::to_string(std::min(n, k.page * 8 + 8)) : " (none)");
  }
  if (fHub.say) fHub.say("Knobs: " + say + ".");
}

Mackie::Shown Mackie::shown() {
  Shown s;
  const std::string& as = fHub.desk.knobs;
  const bool perTrack = as == "pan" || as == "send" || fExt || fHui, flip = fHub.desk.flip && !fHui;
  s.pans = as == "pan" || (perTrack && as != "send");
  fTracks = fM.tracks();
  fDrawing = true;
  fSlots = slots();
  const auto& ts = fTracks;
  const int sel = fM.selectedTrack();
  const bool playing = fM.playing();
  for (auto& t : ts) s.solos |= t.solo;
  for (int i = 0; i < 8; ++i) {
    const int t = track(i);
    const bool on = t >= 0;
    const std::string a = assigned(i), v = levelId(i);
    const CParam p = a.empty() ? CParam() : fM.param(a), l = v.empty() ? CParam() : fM.param(v);
    const CParam &fader = flip ? p : l, &knob = flip ? l : p;
    s.fader[i] = fader.valid() ? fader.norm : 0;
    s.knob[i] = knob.valid() ? knob.norm : -1;
    s.name[i] = !perTrack ? p.name : on ? ts[t].name : "";
    s.value[i] = fTouch.count(i) ? fader.text : fHub.desk.levels ? l.text : p.text;  // a hand on the fader: what the fader does
    s.rgb[i] = on ? ts[t].rgb : 0;
    s.level[i] = on && playing ? fM.levelDb(t) : -120;
    s.sel[i] = on && t == sel;
    s.mute[i] = on && ts[t].mute;
    s.solo[i] = on && ts[t].solo;
    s.rec[i] = on && ts[t].arm;
  }
  s.fader[8] = fM.param("ms").norm;
  const double at = fM.beat() + 1e-6;
  const auto secs = fM.sections();
  for (int i = 0; i < std::min(8, (int)secs.size()); ++i)
    if (at >= secs[(size_t)i].start && at < secs[(size_t)i].start + secs[(size_t)i].len) s.section = i;
  fDrawing = false;
  return s;
}

std::string Mackie::clock() {
  const double b = std::max(0.0, fSeekAt >= 0 ? fSeekTo : fM.beat());
  if (fHub.desk.clock) {  // hours, minutes, seconds, thousandths
    const long ms = (long)std::floor(fM.seconds(b) * 1000 + 1e-6);
    return digits((int)(ms / 3600000), 3, fHui ? '0' : ' ') + digits((int)(ms / 60000 % 60), 2, '0') + digits((int)(ms / 1000 % 60), 2, '0') + digits((int)(ms % 1000), 3, '0');
  }
  const Model::BarPos p = fM.barAt(b + 1e-9);
  const int bar = p.bar;
  const double in = std::max(0.0, b - p.start) / p.beat;  // counts of the bar: eighths in 7/8
  const int beat = (int)std::floor(in + 1e-9), six = (int)std::floor((in - beat) * 4 + 1e-9);
  const int tick = std::min(240, (int)std::floor((in - beat - six * .25) * 960 + 1e-6) + 1);
  return digits(bar + 1, 3, fHui ? '0' : ' ') + digits(beat + 1, 2, fHui ? '0' : ' ') + digits(six + 1, 2, '0') + digits(tick, 3, '0');
}

void Mackie::soon() {
  if (!fOn) return;
  const double t = std::max(fHub.now(), fPainted + 0.033);
  if (fPaintAt < 0 || t < fPaintAt) fPaintAt = t;
}
double Mackie::nextDue() const {
  double d = -1;
  for (double t : {fPaintAt, fPingAt, fSeekAt})
    if (t >= 0 && (d < 0 || t < d)) d = t;
  return d;
}
void Mackie::tick(double t) {
  if (fPingAt >= 0 && fPingAt <= t + .002) { out({0x90, 0, 0}); fPingAt = t + 1; }  // a HUI wants a sign of life every second
  if (fSeekAt >= 0 && fSeekAt <= t + .002) { fSeekAt = -1; fM.setBeat(fSeekTo); soon(); }
  if (fPaintAt >= 0 && fPaintAt <= t + .002) paint();
}

void Mackie::paint() {
  fPainted = fHub.now();
  fPaintAt = fM.playing() ? fPainted + 0.066 : -1;
  const Shown s = shown();
  if (fHui) paintHui(s); else paintMackie(s);
  meters(s);
}

int Mackie::segments(double db) const {
  if (fHui) {  // its lights stand at these levels, the last one is the clip light
    static constexpr double at[12] = {-60, -50, -40, -30, -20, -14, -10, -8, -6, -4, -2, 0};
    int n = 0;
    while (n < 12 && db >= at[n]) ++n;
    return n;
  }
  return db < -60 ? 0 : std::clamp((int)std::lround(db < -30 ? 1 + (db + 60) / 10 : 4 + (db + 30) * 8 / 30), 1, 12);
}
// the levels, while the song plays. A Mackie lets its meters fall by itself, so a level that stays is said again
void Mackie::meters(const Shown& s) {
  const double t = fHub.now();
  for (int i = 0; i < 8; ++i) {
    const int v = segments(s.level[i]);
    if (fHui) {
      if (v == fMeter[i]) continue;
      for (int side = 0; side < 2; ++side) out({0xA0, (uint8_t)i, (uint8_t)(side << 4 | v)});
    } else {
      if (v || fMeter[i]) out({0xD0, (uint8_t)(i << 4 | v)});
      if (s.level[i] >= 0) {
        if (fOver[i] < 0) out({0xD0, (uint8_t)(i << 4 | 14)});
        fOver[i] = t + 2;
      } else if (fOver[i] >= 0 && (t >= fOver[i] || !fM.playing())) {
        out({0xD0, (uint8_t)(i << 4 | 15)});
        fOver[i] = -1;
      }
    }
    fMeter[i] = v;
  }
}

void Mackie::light(const std::string& key, int v, const std::vector<uint8_t>& b) {
  auto [it, fresh] = fOut.try_emplace(key, v);
  if (!fresh && it->second == v) return;
  it->second = v;
  out(b);
}
void Mackie::led(int note, bool on) { light("n" + std::to_string(note), on, {0x90, (uint8_t)note, (uint8_t)(on ? 127 : 0)}); }
void Mackie::zone(int z, int port, bool on) {
  const std::string k = "z" + std::to_string(z) + ":" + std::to_string(port);
  auto [it, fresh] = fOut.try_emplace(k, on);
  if (!fresh && it->second == (int)on) return;
  it->second = on;
  out({0xB0, 0x0C, (uint8_t)z});
  out({0xB0, 0x2C, (uint8_t)(port | (on ? 0x40 : 0))});
}
void Mackie::text(const std::string& key, const std::string& s, std::vector<uint8_t> head) {
  auto it = fText.find(key);
  if (it != fText.end() && it->second == s) return;
  fText[key] = s;
  head.insert(head.end(), s.begin(), s.end());
  head.push_back(0xF7);
  out(head);
}

void Mackie::paintMackie(const Shown& s) {
  for (int i = 0; i < (fExt ? 8 : 9); ++i) {
    const int v = (int)std::lround(std::clamp(s.fader[i], 0.0, 1.0) * 16383);
    if (fTouch.count(i) || fFader[i] == v) continue;  // never against the hand
    fFader[i] = v;
    out({(uint8_t)(0xE0 | i), (uint8_t)(v & 127), (uint8_t)(v >> 7)});
  }
  for (int i = 0; i < 8; ++i) {
    const int ring = s.knob[i] < 0 ? 0 : (s.pans && !fHub.desk.flip ? 0x10 : 0x20) | (1 + (int)std::lround(std::clamp(s.knob[i], 0.0, 1.0) * 10));
    light("r" + std::to_string(i), ring, {0xB0, (uint8_t)(0x30 + i), (uint8_t)ring});
    led(i, s.rec[i]);
    led(8 + i, s.solo[i]);
    led(16 + i, s.mute[i]);
    led(24 + i, s.sel[i]);
  }
  fLcd[0].clear();
  fLcd[1].clear();
  for (int i = 0; i < 8; ++i) { fLcd[0] += cell(s.name[i], 6) + " "; fLcd[1] += cell(s.value[i], 6) + " "; }
  for (int l = 0; l < 2; ++l) text("l" + std::to_string(l), fLcd[l], {0xF0, 0, 0, 0x66, fId, 0x12, (uint8_t)(l * 56)});
  if (fColours) {
    std::string c;
    for (int i = 0; i < 8; ++i) {  // red, green and blue on or off, by the track's colour; no track = dark
      const int r = s.rgb[i] >> 16 & 255, g = s.rgb[i] >> 8 & 255, b = s.rgb[i] & 255, most = std::max({r, g, b});
      c += (char)(track(i) < 0 ? 0 : most == 0 ? 7 : (r * 2 > most ? 1 : 0) | (g * 2 > most ? 2 : 0) | (b * 2 > most ? 4 : 0));
    }
    text("col", c, {0xF0, 0, 0, 0x66, fId, 0x72});
  }
  if (fExt) return;
  const Hub::Desk& k = fHub.desk;
  static constexpr const char* rows[] = {"track", "send", "pan", "plug", "eq", "inst"};
  for (int i = 0; i < 6; ++i) led(40 + i, k.knobs == rows[i]);
  led(50, k.flip);
  led(51, fM.mixerOpen());
  led(52, k.levels);
  for (int i = 0; i < 8; ++i) led(54 + i, i == s.section);
  const std::string mode = fM.autoMode();
  led(74, mode == "Read");
  led(75, mode == "Write");
  led(77, mode == "Touch");
  led(78, mode == "Latch");
  led(90, s.solos);
  led(100, fZoom);
  led(101, fScrub);
  led(113, k.clock);
  led(114, !k.clock);
  led(115, s.solos);
  led(93, !fM.playing());
  led(94, fM.playing());
  led(95, fM.recording());
  led(86, fM.loop());
  led(89, fM.metronome());
  const std::string c = clock();
  for (int k = 0; k < 10; ++k) {
    const int v = segment(c[k], k == 2 || k == 4 || k == 6);
    light("t" + std::to_string(9 - k), v, {0xB0, (uint8_t)(0x40 + 9 - k), (uint8_t)v});
  }
  std::string as = k.knobs == "send" ? "S" + std::to_string((k.send + 1) % 10) : k.knobs == "plug" ? "PL" : k.knobs == "eq" ? "EQ" : k.knobs == "inst" ? "IN" : k.knobs == "track" ? "TR" : "PN";
  light("t11", segment(as[0], false), {0xB0, 0x4B, (uint8_t)segment(as[0], false)});
  light("t10", segment(as[1], false), {0xB0, 0x4A, (uint8_t)segment(as[1], false)});
}

void Mackie::paintHui(const Shown& s) {
  std::string values;
  for (int i = 0; i < 8; ++i) {
    const int v = (int)std::lround(std::clamp(s.fader[i], 0.0, 1.0) * 16383);
    if (!fTouch.count(i) && fFader[i] != v) {
      fFader[i] = v;
      out({0xB0, (uint8_t)i, (uint8_t)(v >> 7)});
      out({0xB0, (uint8_t)(0x20 + i), (uint8_t)(v & 127)});
    }
    const int ring = s.knob[i] < 0 ? 0 : 0x11 + (int)std::lround(std::clamp(s.knob[i], 0.0, 1.0) * 10);
    light("r" + std::to_string(i), ring, {0xB0, (uint8_t)(0x10 + i), (uint8_t)ring});
    zone(i, 1, s.sel[i]);
    zone(i, 2, s.mute[i]);
    zone(i, 3, s.solo[i]);
    zone(i, 7, s.rec[i]);
    text("s" + std::to_string(i), cell(s.name[i], 4), {0xF0, 0, 0, 0x66, 5, 0, 0x10, (uint8_t)i});
    values += cell(s.value[i], 4) + " ";
  }
  for (int i = 0; i < 5; ++i) zone(0x0B, 7 - i, fHub.desk.knobs == "send" && fHub.desk.send == i);
  zone(0x0B, 2, fHub.desk.knobs != "send");
  const std::string mode = fM.autoMode();
  zone(0x18, 1, mode == "Latch");
  zone(0x18, 2, mode == "Read");
  zone(0x18, 4, mode == "Write");
  zone(0x18, 5, mode == "Touch");
  zone(0x16, 0, fHub.desk.clock);
  zone(0x16, 2, !fHub.desk.clock);
  zone(0x16, 3, s.solos);
  zone(0x0E, 3, !fM.playing());
  zone(0x0E, 4, fM.playing());
  zone(0x0E, 5, fM.recording());
  zone(0x0F, 3, fM.loop());
  const auto ts = fM.tracks();
  const int sel = fM.selectedTrack(), a = fHub.desk.first + (fExt ? 8 : 0);
  const std::string all = cell("Fortuan", 10) + cell("Tracks " + std::to_string(a + 1) + "-" + std::to_string(std::min((int)ts.size(), a + 8)), 15) +
                          cell(sel >= 0 && sel < (int)ts.size() ? ts[sel].name : "", 15) + values;
  for (int z = 0; z < 8; ++z) text("m" + std::to_string(z), all.substr(z * 10, 10), {0xF0, 0, 0, 0x66, 5, 0, 0x12, (uint8_t)z});
  const std::string c = clock();
  std::string d;
  for (int k = 6; k >= 0; --k) d += (char)(c[k] - '0' + (k == 2 || k == 4 ? 0x10 : 0));
  text("tc", d, {0xF0, 0, 0, 0x66, 5, 0, 0x11});
}

// ---------------------------------------------------------------- what the hand does
void Mackie::fader(int i, double v) {
  const auto held = fTouch.find(i);  // a fader in the hand stays on what it was on, also when the bank moves
  const std::string id = held != fTouch.end() ? held->second : faderId(i);
  if (id.empty()) return;
  fM.setParam(id, std::clamp(v, 0.0, 1.0));
  fFader[i] = (int)std::lround(v * 16383);  // it stands there already
}
void Mackie::nudge(const std::string& id, double d) {
  if (id.empty()) return;
  const double cur = fM.param(id).norm;
  auto it = fAcc.find(id);
  double r = it == fAcc.end() || std::fabs(it->second - cur) > .02 ? cur : it->second;  // a choice with few steps still turns
  r = std::clamp(r + d, 0.0, 1.0);
  fAcc[id] = r;
  fM.setParam(id, r);
}
void Mackie::moveBank(int by) {
  const int n = (int)fM.tracks().size(), was = fHub.desk.first;
  fHub.desk.first = std::clamp(fHub.desk.first + by, 0, std::max(0, n - 1));
  if (fHub.desk.first == was) return;
  if (fHub.say) fHub.say("Faders: tracks " + std::to_string(fHub.desk.first + 1) + " to " + std::to_string(std::min(n, fHub.desk.first + 8)) + ".");
  fHub.appChangedSoon();  // an extender moves along
}
void Mackie::seek(double b) {
  b = std::max(0.0, b);
  if (!fM.playing()) { fM.setBeat(b); return; }
  fSeekTo = b;  // while playing: one jump when the wheel rests, not a stutter
  fSeekAt = fHub.now() + 0.18;
}
void Mackie::jog(int steps) {
  double b = fSeekAt >= 0 ? fSeekTo : fM.beat();
  if (fShift) {
    for (int i = 0; i < steps; ++i) { const Model::BarPos p = fM.barAt(b + 1e-6); b = p.start + p.len; }
    for (int i = 0; i > steps && b > 0; --i) b = fM.barAt(std::max(0.0, b - 1e-3)).start;
  }
  else {
    const double per = fScrub ? 32 : 4;  // Scrub: fine steps
    b = std::round((b + steps / per) * per) / per;
  }
  seek(b);
}

// F1 to F8: a part in Live, else the start of a section of the song
void Mackie::section(int i) {
  const CLive l = fM.live();
  if (l.can && l.on) {
    if (i < (int)l.parts.size()) fM.livePart(i);
    return;
  }
  const auto s = fM.sections();
  if (i < (int)s.size()) seek(s[(size_t)i].start);
  else if (fHub.say) fHub.say("F1 to F8 go to the song's sections. There is no section " + std::to_string(i + 1) + " yet.");
}

void Mackie::button(const std::string& k, bool on, int i) {
  if (k == "shift") { fShift = on; return; }
  if (k == "marker") {  // held with Rewind or Fast forward: from marker to marker; alone: a new one
    if (!on && fMarker && !fMarkerUsed) fM.runCommand("arr.marker");
    fMarker = on;
    fMarkerUsed = false;
    if (!fHui) led(84, on);
    return;
  }
  if (k == "touch") {
    if (on == (fTouch.count(i) > 0)) return;
    if (on) {
      const std::string id = faderId(i);
      fTouch[i] = id;
      if (!id.empty()) fM.gestureBegin(id);
    } else {
      const std::string id = fTouch[i];
      fTouch.erase(i);
      fFader[i] = -1;  // let go: the motor takes its place again
      if (!id.empty()) fM.gestureEnd(id);
    }
    return;
  }
  if (!on || k.empty()) return;
  Follow& f = fHub.follow();
  const int bank = 8 * (fHub.surfaces("mcu") + fHub.surfaces("hui"));
  if (k == "rec" || k == "solo" || k == "mute" || k == "sel") {
    const int t = track(i);
    if (t < 0) return;
    const CTrack c = fM.tracks()[t];
    if (k == "sel") fM.selectTrack(t);
    else if (k == "rec") { if (!c.group) fM.pressArm(t, fShift); }
    else if (k == "mute") fM.setMute(t, !c.mute);
    else fM.pressSolo(t, fShift);
  } else if (k == "push") {  // a knob pressed: back to its default
    const std::string id = knobId(i);
    if (!id.empty()) fM.setParam(id, fM.paramDefault(id));
  } else if (k == "pan" || k == "send" || k == "plug" || k == "eq" || k == "inst" || k == "track") {
    assign(k);
    fHub.appChangedSoon();
  } else if (k.size() == 5 && k.rfind("send", 0) == 0) {  // HUI: a button for each of five sends
    const int n = k[4] - '0', all = (int)fM.returns().size();
    if (n >= all) { if (fHub.say) fHub.say("This song has " + std::to_string(all) + (all == 1 ? " return track." : " return tracks.")); return; }
    fHub.desk.knobs = "";
    fHub.desk.send = n;
    assign("send");
  } else if (k == "flip") {
    fHub.desk.flip = !fHub.desk.flip;
    fHub.appChangedSoon();
  } else if (k == "mixer") {
    fM.openMixer(!fM.mixerOpen());
  } else if (k == "levels") {
    fHub.desk.levels = !fHub.desk.levels;
    fHub.appChangedSoon();
  } else if (k == "clock") {
    fHub.desk.clock = !fHub.desk.clock;
    fHub.appChangedSoon();
  } else if (k == "f") {
    section(i);
  } else if (k.size() == 2 && k[0] == 'f' && k[1] < '8') {
    section(k[1] - '0');
  } else if (k == "read" || k == "write" || k == "touchauto" || k == "latch") {
    fM.setAutoMode(k == "read" ? "Read" : k == "write" ? "Write" : k == "latch" ? "Latch" : "Touch");
  } else if (k == "unsolo") {
    const auto ts = fM.tracks();
    for (int t = 0; t < (int)ts.size(); ++t) if (ts[(size_t)t].solo) fM.setSolo(t, false);
  } else if (k == "zoom") {
    fZoom = !fZoom;
  } else if (k == "scrub") {
    fScrub = !fScrub;
  } else if (k == "home" || k == "end") {
    seek(k == "home" ? 0 : fM.songBeats());
  } else if (k == "footA") {
    f.command("play");
  } else if (k == "bankL" || k == "bankR") {
    moveBank(k == "bankR" ? bank : -bank);
  } else if (k == "chL" || k == "chR") {
    moveBank(k == "chR" ? 1 : -1);
  } else if (k == "play") {
    if (!fM.playing()) fM.play();
  } else if (k == "stop") {
    f.command("stop");
  } else if (k == "record") {
    fM.record();
  } else if (k == "cycle") {
    f.command("loop");
  } else if (k == "click") {
    f.command("click");
  } else if ((k == "rew" || k == "ff") && fMarker) {
    fMarkerUsed = true;
    fM.runCommand(k == "ff" ? "transport.nextMark" : "transport.prevMark");
  } else if (k == "rew" || k == "ff") {
    const double b = fSeekAt >= 0 ? fSeekTo : fM.beat(), bar = fM.barAt(b + 1e-6).start;
    seek(k == "ff" ? bar + fM.barAt(b + 1e-6).len : b - bar > .1 ? bar : fM.barAt(std::max(0.0, bar - 1e-3)).start);
  } else if (k == "undo") {
    if (fShift) fM.redo(); else fM.undo();
  } else if (k == "save") {
    fM.save();
  } else if (fZoom && (k == "left" || k == "right")) {
    fM.runCommand(k == "right" ? "view.zoomTimeIn" : "view.zoomTimeOut");
  } else if (k == "up" || k == "down") {
    f.command(k == "up" ? "trkPrev" : "trkNext");
  } else if (k == "left" || k == "right") {
    f.command(k == "left" ? "devPrev" : "devNext");
  }
}

bool Mackie::message(const uint8_t* b, size_t n) {
  if (!fHui && n >= 7 && b[0] == 0xF0 && b[1] == 0 && b[2] == 0 && b[3] == 0x66) {  // the box tells who it is
    fId = b[4];
    if (b[5] == 1 && n == 18 && (fId == 0x10 || fId == 0x11)) {  // the first Logic Control wants a sum solved before it listens
      const int l1 = b[13], l2 = b[14], l3 = b[15], l4 = b[16];
      std::vector<uint8_t> r = {0xF0, 0, 0, 0x66, fId, 2};
      r.insert(r.end(), b + 6, b + 13);
      for (int v : {l1 + (l2 ^ 0x0A) - l4, (l3 >> 4) ^ (l1 + l4), (l4 - (l3 << 2)) ^ (l1 | l2), l2 - l3 + (0xF0 ^ (l4 << 4))}) r.push_back((uint8_t)(v & 127));
      r.push_back(0xF7);
      out(r);
    } else if (b[5] == 1 || b[5] == 3 || b[5] == 6) sayAgain();  // ready: it shows nothing yet
    return true;
  }
  if (n < 2 || b[0] >= 0xF0) return false;
  const int c = b[0] & 0xF0, ch = b[0] & 15, d1 = b[1], d2 = n > 2 ? b[2] : 0;
  if (fHui) {
    if (c != 0xB0) return true;  // the answer to the sign of life
    if (d1 == 0x0F) { fZone = d2; return true; }
    if (d1 == 0x2F) button(huiButton(fZone, d2 & 15), d2 & 0x40, fZone < 8 ? fZone : 0);
    else if (d1 < 8) { fHigh[d1] = d2; return true; }
    else if (d1 >= 0x20 && d1 < 0x28) fader(d1 - 0x20, (fHigh[d1 - 0x20] << 7 | d2) / 16383.0);
    else {
      const int dl = d2 > 0x40 ? d2 - 0x40 : -d2;
      if (d1 >= 0x40 && d1 < 0x48) nudge(knobId(d1 - 0x40), dl / (fShift ? 1000. : 100.));
      else if (d1 == 0x0D) jog(dl);
    }
  } else if (c == 0xE0) {
    if (ch <= 8) fader(ch, (d2 << 7 | d1) / 16383.0);
  } else if (c == 0x90 || c == 0x80) {
    auto it = notes().find(d1);
    if (it != notes().end()) button(it->second.first, c == 0x90 && d2 > 0, it->second.second);
  } else if (c == 0xB0) {
    const int dl = d2 & 0x40 ? -(d2 & 0x3F) : d2 & 0x3F;
    if (d1 >= 16 && d1 < 24) nudge(knobId(d1 - 16), dl / (fShift ? 1000. : 100.));
    else if (d1 == 60) jog(dl);
  }
  soon();
  return true;
}

}  // namespace fn::ctl
