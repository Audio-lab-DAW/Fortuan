// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NGP7 part C): DAWproject export and the XML reader, see dawproject.h.
#include "rest/dawproject.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_map>

#include "devices/catalog.h"
#include "devices/plug_face.h"
#include "devices/song_link.h"
#include "fn_version.h"
#include "imports/daw_read.h"
#include "json.h"
#include "song/knobs.h"
#include "song/shape.h"
#include "song/song.h"
#include "zip.h"

namespace fn::rest {

namespace fs = std::filesystem;
using fm::Value;

// ---------------------------------------------------------------- XML
std::string XmlNode::attr(const std::string& k, const std::string& def) const {
  for (auto& a : attrs) if (a.first == k) return a.second;
  return def;
}
double XmlNode::num(const std::string& k, double def) const {
  const std::string v = attr(k);
  if (v.empty()) return def;
  char* e = nullptr;
  const double d = std::strtod(v.c_str(), &e);
  return e && e != v.c_str() ? d : def;
}
const XmlNode* XmlNode::child(const std::string& n) const {
  for (auto& k : kids) if (k.name == n) return &k;
  return nullptr;
}

std::string xmlEsc(const std::string& s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      default: o += c;
    }
  }
  return o;
}

namespace {
std::string unesc(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '&') { o += s[i]; continue; }
    const size_t e = s.find(';', i);
    if (e == std::string::npos) { o += s[i]; continue; }
    const std::string ent = s.substr(i + 1, e - i - 1);
    if (ent == "amp") o += '&';
    else if (ent == "lt") o += '<';
    else if (ent == "gt") o += '>';
    else if (ent == "quot") o += '"';
    else if (ent == "apos") o += '\'';
    else if (!ent.empty() && ent[0] == '#') {
      const long cp = ent.size() > 1 && ent[1] == 'x' ? std::strtol(ent.c_str() + 2, nullptr, 16) : std::strtol(ent.c_str() + 1, nullptr, 10);
      if (cp < 0x80) o += (char)cp;
      else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 63)); }
      else { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
    } else { o += s.substr(i, e - i + 1); }
    i = e;
  }
  return o;
}
struct XmlParser {
  const std::string& s;
  size_t i = 0;
  int depth = 0;
  size_t elements = 0;  // each takes far more memory than its few bytes of text
  std::string err;
  void ws() { while (i < s.size() && std::isspace((unsigned char)s[i])) ++i; }
  bool skipMisc() {  // comments, <? ?>, <!DOCTYPE>
    for (;;) {
      ws();
      if (s.compare(i, 4, "<!--") == 0) { size_t e = s.find("-->", i); if (e == std::string::npos) return false; i = e + 3; }
      else if (s.compare(i, 2, "<?") == 0) { size_t e = s.find("?>", i); if (e == std::string::npos) return false; i = e + 2; }
      else if (s.compare(i, 2, "<!") == 0 && s.compare(i, 9, "<![CDATA[") != 0) { size_t e = s.find('>', i); if (e == std::string::npos) return false; i = e + 1; }
      else return true;
    }
  }
  std::string name() {
    size_t a = i;
    while (i < s.size() && !std::isspace((unsigned char)s[i]) && s[i] != '>' && s[i] != '/' && s[i] != '=') ++i;
    return s.substr(a, i - a);
  }
  bool element(XmlNode& n) {
    if (++depth > 200) { err = "nested too deep"; return false; }
    if (++elements > 16000000) { err = "too many elements"; return false; }
    if (i >= s.size() || s[i] != '<') { err = "expected <"; return false; }
    ++i;
    n.name = name();
    for (;;) {
      ws();
      if (i >= s.size()) { err = "unexpected end"; return false; }
      if (s[i] == '/') { if (s.compare(i, 2, "/>") != 0) { err = "bad />"; return false; } i += 2; --depth; return true; }
      if (s[i] == '>') { ++i; break; }
      std::string k = name();
      ws();
      if (i >= s.size() || s[i] != '=') { err = "attribute without value: " + k; return false; }
      ++i;
      ws();
      if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) { err = "attribute value without quotes"; return false; }
      const char q = s[i++];
      const size_t e = s.find(q, i);
      if (e == std::string::npos) { err = "unclosed attribute"; return false; }
      n.attrs.push_back({k, unesc(s.substr(i, e - i))});
      i = e + 1;
    }
    for (;;) {  // content
      const size_t lt = s.find('<', i);
      if (lt == std::string::npos) { err = "unclosed <" + n.name + ">"; return false; }
      n.text += unesc(s.substr(i, lt - i));
      i = lt;
      if (s.compare(i, 9, "<![CDATA[") == 0) {
        const size_t e = s.find("]]>", i);
        if (e == std::string::npos) { err = "unclosed CDATA"; return false; }
        n.text += s.substr(i + 9, e - i - 9);
        i = e + 3;
      } else if (s.compare(i, 4, "<!--") == 0 || s.compare(i, 2, "<?") == 0) {
        if (!skipMisc()) { err = "unclosed comment"; return false; }
      } else if (s.compare(i, 2, "</") == 0) {
        const size_t e = s.find('>', i);
        if (e == std::string::npos) { err = "unclosed end tag"; return false; }
        i = e + 1;
        --depth;
        return true;
      } else {
        n.kids.emplace_back();
        if (!element(n.kids.back())) return false;
      }
    }
  }
};

std::string fmt(double d) { char b[40]; std::snprintf(b, sizeof b, "%.6g", d); return b; }
std::string hexColor(SkColor c) { char b[16]; std::snprintf(b, sizeof b, "#%02x%02x%02x", (int)SkColorGetR(c), (int)SkColorGetG(c), (int)SkColorGetB(c)); return b; }
}  // namespace

bool parseXml(const std::string& text, XmlNode& root, std::string& err) {
  XmlParser p{text};
  if (!p.skipMisc() || p.i >= text.size()) { err = "no XML element"; return false; }
  if (!p.element(root)) { err = p.err; return false; }
  return true;
}

// a line between two dots of f, as straight pieces that stay within `tol` of it
namespace {
void straight(const std::function<double(double)>& f, double a, double b, double tol, std::vector<double>& at, int depth = 0) {
  const double m = (a + b) / 2, fa = f(a), fb = f(b);
  bool ok = depth >= 7 || b - a < 1 / 64.0;
  if (!ok) {
    ok = true;
    for (double t : {0.25, 0.5, 0.75}) ok = ok && std::fabs(f(a + (b - a) * t) - (fa + (fb - fa) * t)) <= tol;
  }
  if (ok) { at.push_back(b); return; }
  straight(f, a, m, tol, at, depth + 1);
  straight(f, m, b, tol, at, depth + 1);
}
std::string count(size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }
std::string some(const std::set<std::string>& names) {  // "A, B, C and 4 more"
  std::string o;
  size_t i = 0;
  for (auto& n : names) {
    if (i == 4 && names.size() > 5) return o + " and " + std::to_string(names.size() - 4) + " more";
    o += (i ? (i + 1 == names.size() ? " and " : ", ") : "") + n;
    ++i;
  }
  return o;
}
}  // namespace

// ---------------------------------------------------------------- export
namespace {
bool on(const Value& v) { return v.isBool() ? v.boolean() : v.isNum() && v.num() != 0; }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
std::string fromBase64(const std::string& s) {
  std::string o;
  uint32_t v = 0;
  int bits = 0;
  for (char c : s) {
    const int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (d < 0) continue;
    v = v << 6 | (uint32_t)d;
    if ((bits += 6) >= 8) { bits -= 8; o += (char)(v >> bits & 255); }
  }
  return o;
}
double at(const std::map<std::string, double>& m, const char* k, double def) { auto i = m.find(k); return i == m.end() ? def : i->second; }

struct Export {
  const song::Song& s;
  const DawExtra& extra;
  const Value S, T;
  std::ostringstream x;
  int nid = 0;
  std::string id() { return "id" + std::to_string(nid++); }

  struct Param { std::string id, unit; std::function<double(double)> out; };  // out: a lane's 0 .. 1 -> the file's number
  std::map<std::string, Param> params;  // knob id -> what stands in the file
  std::vector<DawPack::Sound> files;
  std::vector<std::string> trackIds, chanIds;
  std::unordered_map<std::string, size_t> byId;
  // what stays behind
  std::set<std::string> devices, instruments, plain;
  size_t missing = 0, shapes = 0, edited = 0, mutedNotes = 0, launch = 0;
  bool clap = false, au = false;

  Export(const song::Song& song, const DawExtra& e) : s(song), extra(e), S(song.value()), T(S.get("tracks")) {}

  bool laneOn(const std::string& pid) const {
    auto a = s.pauto.find(pid);
    return a != s.pauto.end() && !a->second.empty() && !on(S.get("pautoOff").get(pid));
  }
  std::string real(const char* tag, const char* unit, double v, double lo, double hi, const std::string& pid = "", std::function<double(double)> out = nullptr) {
    const std::string i = id();
    if (!pid.empty()) params[pid] = {i, unit, std::move(out)};
    return std::string("<") + tag + " max=\"" + fmt(hi) + "\" min=\"" + fmt(lo) + "\" unit=\"" + unit + "\" value=\"" + fmt(v) + "\" id=\"" + i + "\" name=\"" + tag + "\"/>";
  }

  // ------------------------------------------------------------ devices
  void plug(const dev::DeviceState& d, const std::string& pre, const std::string& in, bool off) {
    auto str = [&](const char* k) { auto i = d.s.find(k); return i == d.s.end() ? std::string() : i->second; };
    const std::string path = str("path"), uid = str("uid"), key = str("key");
    std::string low = path;
    for (char& c : low) c = (char)std::tolower((unsigned char)c);
    const bool isAu = path.rfind("au:", 0) == 0, isClap = low.size() > 5 && low.compare(low.size() - 5, 5, ".clap") == 0;
    const char* tag = isAu ? "AuPlugin" : isClap ? "ClapPlugin" : "Vst3Plugin";
    (isAu ? au : clap) |= isAu || isClap;
    std::string hex, dev = uid;
    for (char c : uid) if (std::isxdigit((unsigned char)c)) hex += (char)std::toupper((unsigned char)c);
    if (!isAu && !isClap && hex.size() == 32) {
      dev = hex;
      for (char& c : dev) c = (char)std::tolower((unsigned char)c);
      for (int p : {20, 16, 12, 8}) dev.insert((size_t)p, "-");
    } else if (isAu && path.size() == 27) {  // its three codes as the letters they are
      dev.clear();
      for (int k = 0; k < 12; ++k) { if (k && k % 4 == 0) dev += ':'; dev += (char)std::strtol(path.substr(3 + 2 * (size_t)k, 2).c_str(), nullptr, 16); }
      for (char& c : dev) if ((unsigned char)c < 32 || (unsigned char)c > 126) c = '_';
    }
    x << in << "<" << tag << " deviceID=\"" << xmlEsc(dev) << "\" deviceName=\"" << xmlEsc(str("name")) << "\" deviceRole=\"" << (d.inst ? "instrument" : "audioFX")
      << "\" loaded=\"true\" id=\"" << id() << "\" name=\"" << xmlEsc(str("name")) << "\">\n";
    std::vector<std::string> own;
    for (auto& [pid, pts] : s.pauto) if (pid.rfind(pre, 0) == 0 && dev::plugParam(pid.substr(pre.size())) && laneOn(pid)) own.push_back(pid);
    std::sort(own.begin(), own.end());
    if (!own.empty()) {
      x << in << "  <Parameters>\n";
      for (auto& pid : own) {
        const std::string i = id();
        params[pid] = {i, "normalized", [](double v) { return v; }};
        const song::Knob k = song::findKnob(song::knobTracks(S, pid), pid);
        x << in << "    <RealParameter max=\"1\" min=\"0\" unit=\"normalized\" value=\"" << fmt(s.pauto.at(pid).front().v) << "\" parameterID=\""
          << (int32_t)(uint32_t)std::strtoul(pid.c_str() + pre.size() + 1, nullptr, 10) << "\" id=\"" << i << "\" name=\"" << xmlEsc(k.label) << "\"/>\n";
      }
      x << in << "  </Parameters>\n";
    }
    x << in << "  <Enabled value=\"" << (off || !d.on ? "false" : "true") << "\" id=\"" << id() << "\" name=\"On/Off\"/>\n";
    std::string st = fromBase64(s.plugState(key)), ext;
    if (st.size() > 4) {  // as the app packs it: four letters, then the plug-in's own bytes
      const std::string how = st.substr(0, 4);
      if (how == "ALV3" && st.size() >= 12) {
        const size_t a = fm::zip::rd32(st.data() + 4), b = 8 + a + 4 <= st.size() ? fm::zip::rd32(st.data() + 8 + a) : 0;
        st = 8 + a + 4 + b <= st.size() ? imports::vstPreset(hex, st.substr(8, a), st.substr(12 + a, b)) : "";
        ext = ".vstpreset";
      } else if (how == "ALCP") { st = st.substr(4); ext = ".clap-preset"; }
      else if (how == "ALAU") { st = st.substr(4); ext = ".aupreset"; }
      if (!ext.empty() && !st.empty()) {
        const std::string name = "plugins/plugin-" + std::to_string(files.size() + 1) + ext;
        files.push_back({name, "", std::move(st)});
        x << in << "  <State path=\"" << name << "\"/>\n";
      }
    }
    x << in << "</" << tag << ">\n";
  }

  // Fortuan's EQ, compressor, gate and limiter as the format's own simple ones; false = the format has none like it
  bool simple(const dev::DeviceState& d, const std::string& pre, const std::string& in, bool off) {
    const char* tag = d.type == "eq" ? "Equalizer" : d.type == "comp" ? "Compressor" : d.type == "gate" ? "NoiseGate" : d.type == "limit" ? "Limiter" : nullptr;
    const dev::DeviceDef* def = tag ? dev::Catalog::get().fx(d.type) : nullptr;
    if (!def) return false;
    x << in << "<" << tag << " deviceName=\"" << xmlEsc(def->name) << "\" deviceRole=\"audioFX\" loaded=\"true\" id=\"" << id() << "\" name=\"" << xmlEsc(def->name) << "\">\n";
    x << in << "  <Enabled value=\"" << (off || !d.on ? "false" : "true") << "\" id=\"" << id() << "\" name=\"On/Off\"/>\n";
    auto dial = [&](const char* el, const char* key, const char* unit, double lo, double hi, std::function<double(double)> conv = nullptr) {
      const dev::ParamDef* q = def->param(key);
      if (!q) return;
      auto to = [conv](double v) { return conv ? conv(v) : v; };
      x << in << "  " << real(el, unit, to(at(d.v, key, q->def)), lo, hi, pre + key, [q, to](double n) { return to(q->fromNorm(n)); }) << "\n";
    };
    const auto sec = [](double ms) { return ms / 1000; };
    const auto share = [](double r) { return 100 * (1 - 1 / std::max(1.0, r)); };
    const double og = at(d.v, "og", 0);
    if (d.type == "eq") {
      int n = 0;
      for (auto& b : d.bands) {
        const char* t = b.t == "peaking" ? "bell" : b.t == "highpass" ? "highPass" : b.t == "lowpass" ? "lowPass" : b.t == "bandpass" ? "bandPass" : b.t == "highshelf" ? "highShelf" : b.t == "lowshelf" ? "lowShelf" : b.t == "notch" ? "notch" : nullptr;
        if (!t) continue;
        const double g = b.g * at(d.v, "gs", 100) / 100;
        x << in << "  <Band type=\"" << t << "\" order=\"" << n++ << "\">\n" << in << "    " << real("Freq", "hertz", b.f, 20, 20000) << "\n" << in << "    " << real("Gain", "decibel", g, -30, 30)
          << "\n" << in << "    " << real("Q", "linear", b.q, 0.1, 40) << "\n" << in << "    <Enabled value=\"" << (b.on ? "true" : "false") << "\" id=\"" << id() << "\" name=\"On\"/>\n" << in << "  </Band>\n";
      }
      dial("OutputGain", "out", "decibel", -24, 24);
    } else if (d.type == "comp") {
      dial("Attack", "attack", "seconds", 0, 1, sec);
      dial("OutputGain", "makeup", "decibel", -40, 40, [og](double v) { return v + og; });
      dial("Ratio", "ratio", "percent", 0, 100, share);
      dial("Release", "release", "seconds", 0, 5, sec);
      dial("Threshold", "threshold", "decibel", -80, 0);
    } else if (d.type == "gate") {
      const auto mode = d.s.find("mode");
      dial("Attack", "att", "seconds", 0, 1, sec);
      dial("Range", "floor", "decibel", -120, 0);
      if (mode != d.s.end() && mode->second == "expander") dial("Ratio", "ratio", "percent", 0, 100, share);
      else x << in << "  " << real("Ratio", "percent", 100, 0, 100) << "\n";
      dial("Release", "rel", "seconds", 0, 5, sec);
      dial("Threshold", "thr", "decibel", -80, 0);
    } else {
      dial("InputGain", "gain", "decibel", -24, 24, [og](double v) { return v + og; });
      dial("OutputGain", "out", "decibel", -24, 24);
      dial("Release", "rel", "seconds", 0, 5, sec);
      dial("Threshold", "ceil", "decibel", -24, 0);
    }
    x << in << "</" << tag << ">\n";
    plain.insert(def->name);
    return true;
  }

  static bool known(const dev::DeviceState& d) {
    const auto p = d.s.find("path"), u = d.s.find("uid");
    std::string path = p == d.s.end() ? "" : p->second;
    for (char& c : path) c = (char)std::tolower((unsigned char)c);
    if (path.rfind("au:", 0) == 0 || (path.size() > 5 && path.compare(path.size() - 5, 5, ".clap") == 0)) return true;
    return u != d.s.end() && std::count_if(u->second.begin(), u->second.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }) == 32;
  }
  void chain(const Value& track, const std::string& in, bool off) {
    if (!track.isObj()) return;
    const std::string tid = text(track.get("id"));
    bool open = false;
    off = off || on(track.get("fxByp"));
    for (const dev::DeviceState& d : dev::devicesOfTrack(track)) {
      const std::string pre = d.inst ? "i:" + tid + ":" : "f:" + tid + ":" + d.id + ":";
      const bool isPlug = d.type == "vst3";
      if (isPlug && !known(d)) {  // a format the file has no place for (LV2)
        const auto n = d.s.find("name");
        (d.inst ? instruments : devices).insert(n == d.s.end() ? "Plug-in" : n->second);
        continue;
      }
      const bool goes = isPlug || (!d.inst && (d.type == "eq" || d.type == "comp" || d.type == "gate" || d.type == "limit"));
      if (!goes) {
        const dev::DeviceDef* def = dev::Catalog::get().find(d.type, d.inst);
        (d.inst ? instruments : devices).insert(def ? def->name : d.type);
        continue;
      }
      if (!open) { x << in << "<Devices>\n"; open = true; }
      if (isPlug) plug(d, pre, in + "  ", off && !d.inst); else simple(d, pre, in + "  ", off);
    }
    if (open) x << in << "</Devices>\n";
  }

  // ------------------------------------------------------------ clips
  static std::string dot(double b, double v, bool hold) {
    return "<RealPoint time=\"" + fmt(b) + "\" value=\"" + fmt(v) + "\" interpolation=\"" + (hold ? "hold" : "linear") + "\"/>";
  }
  std::string constant(const char* expression, const char* unit, double v) {
    return "<Points unit=\"" + std::string(unit) + "\" timeUnit=\"beats\" id=\"" + id() + "\"><Target expression=\"" + expression + "\"/>" + dot(0, v, true) + "</Points>";
  }
  void note(const song::Song::ENote& n, const std::string& in) {
    x << in << "<Note time=\"" << fmt(n.s) << "\" duration=\"" << fmt(n.l) << "\" channel=\"0\" key=\"" << n.p << "\" vel=\"" << fmt(n.v) << "\" rel=\"" << fmt(n.v) << "\"";
    const Value X = n.raw.isObj() ? n.raw.get("nex") : Value();
    std::vector<std::string> parts;
    for (auto [key, expression, unit] : {std::tuple{"ps", "transpose", "semitones"}, {"pp", "pressure", "normalized"}, {"pt", "timbre", "normalized"}}) {
      const Value L = X.isObj() ? X.get(key) : Value();
      if (!L.isArr() || !L.size()) continue;
      std::string p = "<Points unit=\"" + std::string(unit) + "\" timeUnit=\"beats\" id=\"" + id() + "\"><Target expression=\"" + expression + "\"/>";
      for (size_t i = 0; i < L.size(); ++i) if (L.at(i).size() >= 2) p += dot(L.at(i).at(0).num() * n.l, L.at(i).at(1).num(), false);
      parts.push_back(p + "</Points>");
    }
    if (parts.empty()) { x << "/>\n"; return; }
    x << ">\n";
    if (parts.size() > 1) x << in << "  <Lanes timeUnit=\"beats\" id=\"" << id() << "\">\n";
    for (auto& p : parts) x << in << "    " << p << "\n";
    if (parts.size() > 1) x << in << "  </Lanes>\n";
    x << in << "</Note>\n";
  }
  // slot: a clip of the launcher, it goes round
  void clip(const song::Clip& c, const Value& v, bool slot, const std::string& in) {
    if (!c.env.empty()) ++shapes;
    const std::string times = "time=\"" + fmt(slot ? 0 : c.start) + "\" duration=\"" + fmt(c.len) + "\" contentTimeUnit=\"beats\"";
    auto loop = [&](double off) { return slot ? " loopStart=\"" + fmt(off) + "\" loopEnd=\"" + fmt(off + c.len) + "\"" : std::string(); };
    const std::string look = " name=\"" + xmlEsc(c.name) + "\"" + (c.mute ? " enable=\"false\"" : "");
    if (c.midi || c.buf.empty()) {
      x << in << "<Clip " << times << " playStart=\"" << fmt(c.off) << "\"" << loop(c.off) << look << ">\n";
      const Value cc = v.get("cc");
      const bool lanes = cc.isObj() && cc.size();
      if (lanes) x << in << "  <Lanes timeUnit=\"beats\" id=\"" << id() << "\">\n";
      x << in << "    <Notes timeUnit=\"beats\" id=\"" << id() << "\">\n";
      for (auto& n : song::Song::notesFrom(v.get("notes"))) if (n.m) ++mutedNotes; else note(n, in + "      ");
      x << in << "    </Notes>\n";
      if (lanes) {
        const double range = v.get("pbr").isNum() ? v.get("pbr").num() : 2;
        for (uint32_t i = 0; i < cc.obj()->size(); ++i) {
          const std::string key = fm::keyText(cc.obj()->keyAt(i));
          const Value L = cc.obj()->valAt(i);
          const bool bend = key == "pb";
          if (!L.isArr() || !L.size() || (!bend && (key.empty() || key.find_first_not_of("0123456789") != std::string::npos))) continue;
          const bool wide = bend && range != 2;  // the usual bend of 2 semitones counts 0 .. 1, another one says its semitones
          x << in << "    <Points unit=\"" << (wide ? "semitones" : "normalized") << "\" timeUnit=\"beats\" id=\"" << id() << "\"><Target expression=\"" << (bend ? "pitchBend" : "channelController") << "\" channel=\"0\""
            << (bend ? "" : " controller=\"" + key + "\"") << "/>";
          for (size_t q = 0; q < L.size(); ++q) { const double n = L.at(q).get("v").num(); x << dot(L.at(q).get("b").num(), wide ? (n * 2 - 1) * range : n, true); }
          x << "</Points>\n";
        }
        x << in << "  </Lanes>\n";
      }
      x << in << "</Clip>\n";
      return;
    }
    const std::string wav = s.wavPath(c.buf);
    auto au = s.audio.find(c.buf);
    if (wav.empty() || !fs::exists(fs::u8path(wav)) || au == s.audio.end()) { ++missing; return; }
    const Value cd = v.get("cd");
    const double st = cd.get("st").isNum() ? cd.get("st").num() : 0, ct = cd.get("ct").isNum() ? cd.get("ct").num() : 0, pitch = st + ct / 100;
    for (const char* k : {"rev", "pe", "sp", "fx", "gl", "pl", "fm", "mono", "swap", "pol"})
      if (const Value q = cd.get(k); q.isObj() ? q.size() > 0 : q.isArr() ? q.size() > 0 : on(q)) { ++edited; break; }
    std::string zn = "audio/" + c.buf + ".wav";
    for (char& ch : zn) if (!(std::isalnum((unsigned char)ch) || ch == '/' || ch == '.' || ch == '_' || ch == '-')) ch = '_';
    sound(zn, wav);
    const double secs = (double)au->second.len / std::max(1.0, au->second.sr);
    std::vector<song::WarpPt> warp;
    double from = c.off;
    if (c.warpOn && c.warp.size() >= 2) warp = c.warp;
    else if (slot) warp = {{0, 0}, {secs, secs * s.bpm / 60}};
    else { song::Clip k = c; k.warpOn = false; k.dur = secs; warp = s.plainWarp(k); from = c.start - s.recStart(c); }  // its own speed, through every tempo change
    x << in << "<Clip " << times << " playStart=\"" << fmt(from) << "\"" << loop(from) << look;
    if (c.fi > 0 || c.fo > 0) x << " fadeTimeUnit=\"beats\" fadeInTime=\"" << fmt(c.fi) << "\" fadeOutTime=\"" << fmt(c.fo) << "\"";
    x << ">\n";
    const bool lanes = std::fabs(c.gain) > 0.005 || std::fabs(pitch) > 0.005;
    if (lanes) x << in << "  <Lanes timeUnit=\"beats\" id=\"" << id() << "\">\n";
    warps(zn, au->second.ch, secs, au->second.sr, c.warpOn && c.warpMode == "pitch" ? "repitch" : "stretch", warp, in + "    ");
    if (std::fabs(c.gain) > 0.005) x << in << "    " << constant("gain", "linear", std::pow(10, c.gain / 20)) << "\n";
    if (std::fabs(pitch) > 0.005) x << in << "    " << constant("transpose", "semitones", pitch) << "\n";
    if (lanes) x << in << "  </Lanes>\n";
    x << in << "</Clip>\n";
  }
  void warps(const std::string& zn, int ch, double secs, double sr, const char* how, const std::vector<song::WarpPt>& warp, const std::string& in) {
    x << in << "<Warps contentTimeUnit=\"seconds\" timeUnit=\"beats\" id=\"" << id() << "\">\n";
    x << in << "  <Audio algorithm=\"" << how << "\" channels=\"" << ch << "\" duration=\"" << fmt(secs) << "\" sampleRate=\"" << (int)sr << "\" timeUnit=\"seconds\" id=\"" << id()
      << "\">\n" << in << "    <File path=\"" << zn << "\"/>\n" << in << "  </Audio>\n";
    for (auto& w : warp) x << in << "  <Warp time=\"" << fmt(w.b) << "\" contentTime=\"" << fmt(w.s) << "\"/>\n";
    x << in << "</Warps>\n";
  }
  void sound(const std::string& zn, const std::string& disk) {
    for (auto& f : files) if (f.name == zn) return;
    files.push_back({zn, disk, ""});
  }

  // ------------------------------------------------------------ automation
  void lane(const std::string& pid, const std::string& in) {
    const Param& q = params.at(pid);
    const std::vector<song::Pt>& P = s.pauto.at(pid);
    auto f = [&](double b) { return q.out(song::ptsAt(P, b, 0)); };
    double lo = 1e300, hi = -1e300;
    for (auto& p : P) { const double v = q.out(p.v); lo = std::min(lo, v); hi = std::max(hi, v); }
    const double tol = q.unit == "linear" || q.unit == "normalized" ? 0.004 : std::max(1e-6, (hi - lo) * 0.004);
    x << in << "<Points unit=\"" << q.unit << "\" id=\"" << id() << "\">\n" << in << "  <Target parameter=\"" << q.id << "\"/>\n";
    for (size_t i = 0; i < P.size(); ++i) {
      const bool hold = P[i].s == "h";
      x << in << "  " << dot(P[i].b, q.out(P[i].v), hold) << "\n";
      if (hold || i + 1 >= P.size() || P[i + 1].b - P[i].b < 1e-6) continue;
      // inside the piece only: at its end the next dot is written by itself
      auto g = [&](double b) { return b >= P[i + 1].b - 1e-9 ? q.out(P[i + 1].v) : f(b); };
      std::vector<double> at;
      straight(g, P[i].b, P[i + 1].b, tol, at);
      at.pop_back();
      for (double b : at) x << in << "  " << dot(b, g(b), false) << "\n";
    }
    x << in << "</Points>\n";
  }

  void write();
  void leftOut(std::vector<std::string>& left);
};

void Export::write() {
  const std::string tempoId = id(), sigId = id(), master = id(), masterTrack = id();
  const bool finished = !extra.stems.empty(), mastered = finished && !extra.beforeMaster;
  auto whole = [](const Value& v, int def) { return v.isNum() && v.num() >= 1 && v.num() <= 64 ? (int)v.num() : def; };
  x << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Project version=\"1.0\">\n";
  x << "  <Application name=\"Fortuan\" version=\"" FN_APP_VERSION "\"/>\n";
  x << "  <Transport>\n    <Tempo max=\"666\" min=\"20\" unit=\"bpm\" value=\"" << fmt(s.bpm) << "\" id=\"" << tempoId << "\" name=\"Tempo\"/>\n";
  x << "    <TimeSignature denominator=\"" << whole(S.get("sigD"), 4) << "\" numerator=\"" << whole(S.get("sigN"), 4) << "\" id=\"" << sigId
    << "\"/>\n  </Transport>\n  <Structure>\n";
  for (size_t i = 0; i < s.tracks.size(); ++i) { trackIds.push_back(id()); chanIds.push_back(id()); byId[s.tracks[i].id] = i; }
  std::vector<bool> written(s.tracks.size(), false);
  std::function<void(size_t, std::string)> track = [&](size_t i, std::string in) {
    const song::Track& t = s.tracks[i];
    written[i] = true;
    const char* what = t.group ? "tracks" : t.kind == "return" ? "audio" : t.hasNotes() && t.hasAudio() ? "notes audio" : t.audioKind() ? "audio" : "notes";
    const char* role = t.group ? "submix" : t.kind == "return" ? "effect" : "regular";
    std::string dest = master;
    if (auto o = byId.find(t.out); o != byId.end() && o->second != i) dest = chanIds[o->second];
    else if (auto g = byId.find(t.grp); t.out != "master" && g != byId.end() && g->second != i) dest = chanIds[g->second];
    x << in << "<Track contentType=\"" << what << "\" loaded=\"true\" id=\"" << trackIds[i] << "\" name=\"" << xmlEsc(t.name) << "\" color=\""
      << hexColor(t.color) << "\">\n";
    x << in << "  <Channel audioChannels=\"2\" destination=\"" << dest << "\" role=\"" << role << "\" solo=\"" << (t.solo && !finished ? "true" : "false")
      << "\" id=\"" << chanIds[i] << "\">\n";
    chain(T.at((uint32_t)i), in + "    ", false);
    const bool mute = t.mute || (finished && !t.group && t.kind != "return");
    x << in << "    <Mute value=\"" << (mute ? "true" : "false") << "\" id=\"" << id() << "\" name=\"Mute\"/>\n";
    const std::string pan = "t:" + t.id + ":pan", vol = "t:" + t.id + ":vol";
    x << in << "    " << real("Pan", "normalized", (t.panMid() + 1) / 2, 0, 1, pan, [](double n) { return n; }) << "\n";
    // sends: the levels, and those only automation opens
    std::map<std::string, double> sends;
    const std::string sd = "t:" + t.id + ":sd-";
    if (t.kind != "return") {
      for (auto& [rid, v] : t.sends) sends[rid] = v;
      for (auto& [pid, pts] : s.pauto) if (pid.rfind(sd, 0) == 0 && !pts.empty()) sends.emplace(pid.substr(sd.size()), 0);
    }
    for (auto it = sends.begin(); it != sends.end();) it = byId.count(it->first) ? std::next(it) : sends.erase(it);
    auto knob = [&](const std::string& pid) { return [k = song::findKnob(T, pid)](double n) { return k.real(n); }; };
    if (!sends.empty()) {
      x << in << "    <Sends>\n";
      for (auto& [rid, v] : sends) {
        const bool pre = std::find(t.sendPre.begin(), t.sendPre.end(), rid) != t.sendPre.end();
        x << in << "      <Send destination=\"" << chanIds[byId[rid]] << "\" type=\"" << (pre ? "pre" : "post") << "\" id=\"" << id()
          << "\">\n" << in << "        " << real("Volume", "linear", v, 0, 1, sd + rid, knob(sd + rid)) << "\n" << in << "      </Send>\n";
      }
      x << in << "    </Sends>\n";
    }
    x << in << "    " << real("Volume", "linear", t.vol, 0, 2, vol, knob(vol)) << "\n" << in << "  </Channel>\n";
    if (t.group)
      for (size_t k = 0; k < s.tracks.size(); ++k) if (!written[k] && s.tracks[k].grp == t.id) track(k, in + "  ");
    x << in << "</Track>\n";
  };
  for (size_t i = 0; i < s.tracks.size(); ++i) {
    auto g = byId.find(s.tracks[i].grp);
    if (!written[i] && (g == byId.end() || !s.tracks[g->second].group)) track(i, "    ");
  }
  for (size_t i = 0; i < s.tracks.size(); ++i) if (!written[i]) track(i, "    ");
  std::vector<std::string> stemIds;
  if (finished) {  // what each track sounds like here, as audio: the song sounds right where its devices are missing
    const std::string bus = id();
    x << "    <Track contentType=\"tracks\" loaded=\"true\" id=\"" << id() << "\" name=\"Finished sound\" color=\"#f5c84c\">\n      <Channel audioChannels=\"2\" destination=\"" << master
      << "\" role=\"submix\" solo=\"false\" id=\"" << bus << "\">\n        " << real("Volume", "linear", 1, 0, 2) << "\n      </Channel>\n";
    for (auto& q : extra.stems) {
      stemIds.push_back(id());
      const song::Track& t = s.tracks[(size_t)q.track];
      x << "      <Track contentType=\"audio\" loaded=\"true\" id=\"" << stemIds.back() << "\" name=\"" << xmlEsc(t.name) << " (sound)\" color=\"" << hexColor(t.color)
        << "\">\n        <Channel audioChannels=\"2\" destination=\"" << bus << "\" role=\"regular\" solo=\"false\" id=\"" << id() << "\">\n          " << (q.mute ? "<Mute value=\"true\" id=\"" + id() + "\" name=\"Mute\"/>\n          " : "") << real("Volume", "linear", q.vol, 0, 2)
        << "\n        </Channel>\n      </Track>\n";
    }
    x << "    </Track>\n";
  }
  // the Master; its work is in the finished sound already
  x << "    <Track contentType=\"audio notes\" loaded=\"true\" id=\"" << masterTrack << "\" name=\"Master\">\n      <Channel audioChannels=\"2\" role=\"master\" solo=\"false\" id=\"" << master << "\">\n";
  const Value all = dev::tracksAndMaster(S);
  if (all.size() && dev::isMaster(all.at(all.size() - 1))) chain(all.at(all.size() - 1), "        ", mastered);
  x << "        " << real("Volume", "linear", mastered ? 1 : std::pow(10, s.masterDb / 20), 0, 2) << "\n      </Channel>\n    </Track>\n  </Structure>\n";

  x << "  <Arrangement id=\"" << id() << "\">\n    <Lanes timeUnit=\"beats\" id=\"" << id() << "\">\n";
  auto lanesOf = [&](const std::string& tid) {
    std::vector<std::string> v;
    for (auto& [pid, p] : params) if (song::pidTrack(pid) == tid && laneOn(pid) && p.out) v.push_back(pid);
    return v;
  };
  for (size_t ti = 0; ti < s.tracks.size(); ++ti) {
    const song::Track& t = s.tracks[ti];
    const std::vector<std::string> lanes = lanesOf(t.id);
    if (t.clips.empty() && lanes.empty()) continue;
    x << "      <Lanes track=\"" << trackIds[ti] << "\" id=\"" << id() << "\">\n";
    if (!t.clips.empty()) {
      x << "        <Clips id=\"" << id() << "\">\n";
      for (auto& c : t.clips) clip(c, s.clipValue(c.id), false, "          ");
      x << "        </Clips>\n";
    }
    for (auto& pid : lanes) lane(pid, "        ");
    x << "      </Lanes>\n";
  }
  if (const std::vector<std::string> lanes = lanesOf(dev::kMasterId); !lanes.empty() && !mastered) {
    x << "      <Lanes track=\"" << masterTrack << "\" id=\"" << id() << "\">\n";
    for (auto& pid : lanes) lane(pid, "        ");
    x << "      </Lanes>\n";
  }
  for (size_t i = 0; i < stemIds.size(); ++i) {
    const DawStem& q = extra.stems[i];
    song::Clip k;
    k.start = k.off = 0;
    k.dur = q.secs;
    const std::vector<song::WarpPt> warp = s.plainWarp(k);
    const std::string zn = "audio/finished-" + std::to_string(i + 1) + ".wav";
    sound(zn, q.wav);
    x << "      <Lanes track=\"" << stemIds[i] << "\" id=\"" << id() << "\">\n        <Clips id=\"" << id() << "\">\n          <Clip time=\"0\" duration=\"" << fmt(s.tempo.beatOf(q.secs))
      << "\" contentTimeUnit=\"beats\" playStart=\"0\" name=\"" << xmlEsc(s.tracks[(size_t)q.track].name) << "\">\n";
    warps(zn, q.channels, q.secs, q.rate, "stretch", warp, "            ");
    x << "          </Clip>\n        </Clips>\n      </Lanes>\n";
  }
  x << "    </Lanes>\n";
  // sections and markers, in time order
  struct Mark { double b; std::string name; std::string color; };
  std::vector<Mark> marks;
  for (auto& c : s.sections) marks.push_back({c.start, c.name, hexColor(c.color)});
  const Value M = S.get("markers");
  for (uint32_t i = 0; i < M.size(); ++i) marks.push_back({M.at(i).get("b").num(), text(M.at(i).get("name")), text(M.at(i).get("color"))});
  std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.b < b.b; });
  if (!marks.empty()) {
    x << "    <Markers timeUnit=\"beats\" id=\"" << id() << "\">\n";
    for (auto& m : marks) x << "      <Marker time=\"" << fmt(m.b) << "\" name=\"" << xmlEsc(m.name) << "\"" << (m.color.empty() ? "" : " color=\"" + xmlEsc(m.color) + "\"") << "/>\n";
    x << "    </Markers>\n";
  }
  if (const Value tempoMap = S.get("tempo"); tempoMap.size()) {
    x << "    <TempoAutomation unit=\"bpm\" timeUnit=\"beats\" id=\"" << id() << "\">\n      <Target parameter=\"" << tempoId << "\"/>\n      " << dot(0, s.bpm, !on(S.get("tempoRamp0"))) << "\n";
    for (uint32_t i = 0; i < tempoMap.size(); ++i) x << "      " << dot(tempoMap.at(i).get("b").num(), tempoMap.at(i).get("bpm").num(), !on(tempoMap.at(i).get("ramp"))) << "\n";
    x << "    </TempoAutomation>\n";
  }
  if (const Value sigs = S.get("sigs"); sigs.size()) {
    x << "    <TimeSignatureAutomation timeUnit=\"beats\" id=\"" << id() << "\">\n      <Target parameter=\"" << sigId << "\"/>\n";
    for (uint32_t i = 0; i < sigs.size(); ++i)
      x << "      <TimeSignaturePoint time=\"" << fmt(sigs.at(i).get("b").num()) << "\" numerator=\"" << whole(sigs.at(i).get("n"), 4) << "\" denominator=\""
        << whole(sigs.at(i).get("d"), 4) << "\"/>\n";
    x << "    </TimeSignatureAutomation>\n";
  }
  x << "  </Arrangement>\n";
  if (s.ses.any()) {
    x << "  <Scenes>\n";
    for (int i : s.ses.order()) {
      const song::SesScene& sc = s.ses.scenes[(size_t)i];
      x << "    <Scene id=\"" << id() << "\" name=\"" << xmlEsc(sc.name) << "\">\n      <Lanes timeUnit=\"beats\" id=\"" << id() << "\">\n";
      for (size_t ti = 0; ti < s.tracks.size(); ++ti) {
        const song::SlotClip* c = s.ses.slot(s.tracks[ti].id, sc.id);
        if (!c) continue;
        x << "        <ClipSlot hasStop=\"true\" track=\"" << trackIds[ti] << "\" id=\"" << id() << "\">\n";
        clip(*c, s.slotValue(s.tracks[ti].id, sc.id), true, "          ");
        x << "        </ClipSlot>\n";
        ++launch;
      }
      x << "      </Lanes>\n    </Scene>\n";
    }
    x << "  </Scenes>\n";
  }
  x << "</Project>\n";
}

void Export::leftOut(std::vector<std::string>& left) {
  size_t autoOther = 0, autoOff = 0;
  for (auto& [pid, pts] : s.pauto) {
    if (pts.empty()) continue;
    if (!laneOn(pid)) ++autoOff; else if (!params.count(pid)) ++autoOther;
  }
  if (!extra.stems.empty()) left.push_back("Group \"Finished sound\" plays every track as it sounds here. Tracks with notes are muted beside it");
  if (missing) left.push_back("Left out: " + count(missing, "audio clip", "audio clips") + " without an audio file");
  if (!instruments.empty()) left.push_back("Left out: sound of instruments (" + some(instruments) + "). Their notes are there");
  if (!devices.empty()) left.push_back("Left out: effects (" + some(devices) + ")");
  if (!plain.empty()) left.push_back("Main settings only: " + some(plain));
  if (clap) left.push_back("CLAP plug-ins open in Bitwig Studio, not in Studio One");
  if (au) left.push_back("Audio Units do not open in Bitwig Studio");
  if (autoOther) left.push_back("Left out: automation of " + count(autoOther, "instrument or effect knob", "instrument and effect knobs"));
  if (autoOff) left.push_back("Left out: " + count(autoOff, "automation lane that is", "automation lanes that are") + " switched off");
  if (shapes) left.push_back("Left out: envelopes inside " + count(shapes, "clip", "clips"));
  if (edited) left.push_back("Left out: edits inside " + count(edited, "audio clip", "audio clips") + " (reverse, Pitch Editor, clip effects)");
  if (mutedNotes) left.push_back("Left out: " + count(mutedNotes, "muted note", "muted notes"));
  if (launch) left.push_back(count(launch, "launcher clip", "launcher clips") + " for Bitwig Studio: Studio One does not read them");
}
}  // namespace

DawPack buildDawproject(const song::Song& s, std::vector<std::string>* left, const DawExtra& extra) {
  Export e(s, extra);
  e.write();
  if (left) e.leftOut(*left);
  return {e.x.str(), s.name, std::move(e.files)};
}
bool exportDawproject(const song::Song& s, const std::string& path, std::string& err, std::vector<std::string>* left, const DawExtra& extra) {
  std::vector<std::string> out;
  if (!packDawproject(buildDawproject(s, &out, extra), path, err)) return false;
  if (left) left->insert(left->end(), out.begin(), out.end());
  return true;
}

bool packDawproject(const DawPack& p, const std::string& path, std::string& err) {
  const std::string meta = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<MetaData>\n  <Title>" + xmlEsc(p.title) +
                           "</Title>\n  <Comment>Exported from Fortuan</Comment>\n</MetaData>\n";
  // piece by piece into a file beside it, which takes its place at the end: a song with many sounds never stands in memory whole
  const fs::path to = fs::u8path(path), part = fs::u8path(path + ".part");
  std::error_code ec;
  std::ofstream o(part, std::ios::binary);
  auto fail = [&](const std::string& why) { o.close(); fs::remove(part, ec); err = why; return false; };
  fm::zip::Writer w;
  auto flush = [&] { const std::string b = w.take(); o.write(b.data(), (std::streamsize)b.size()); return (bool)o; };
  if (!w.add("project.xml", p.xml, true) || !w.add("metadata.xml", meta, true)) return fail("cannot pack the project");
  if (!flush()) return fail("cannot write " + path);
  for (auto& f : p.sounds) {
    std::string b = f.bytes;
    if (!f.disk.empty()) {
      std::ifstream in(fs::u8path(f.disk), std::ios::binary);
      b.assign((std::istreambuf_iterator<char>(in)), {});
    }
    // a track that is silent for long packs well (minutes of zeros), music does not and is stored as it is
    size_t zeros = 0;
    for (size_t i = 0; i < b.size(); i += 997) zeros += b[i] == 0;
    if (b.empty() || !w.add(f.name, b, zeros * 997 > b.size() / 4)) return fail("cannot read " + (f.disk.empty() ? f.name : f.disk));
    if (!flush()) return fail("cannot write " + path);
  }
  w.finish();
  if (!flush()) return fail("cannot write " + path);
  o.close();
  fs::rename(part, to, ec);
  if (ec) return fail("cannot write " + path);
  return true;
}

}  // namespace fn::rest
