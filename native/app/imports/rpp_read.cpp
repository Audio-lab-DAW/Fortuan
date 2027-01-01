// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a REAPER project (see rpp_read.h). The file is text: a line holds words, "<NAME ..." opens a block and ">"
// closes it; times are seconds. What the numbers sound like (fades, faders, envelopes) was measured from REAPER's own renders.
#include "imports/rpp_read.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>

#include "files/audio.h"
#include "imports/plug_state.h"
#include "song/tempo.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {
std::string U(const fs::path& p) { const auto s = p.generic_u8string(); return std::string(s.begin(), s.end()); }
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }

struct Node {
  std::vector<std::string> w;  // its words, the name first
  std::vector<Node> kids;      // lines and blocks inside it, in the file's order
  bool block = false;
  bool is(const char* n) const { return !w.empty() && w[0] == n; }
  std::string str(size_t i) const { return i < w.size() ? w[i] : std::string(); }
  double num(size_t i, double def = 0) const {
    if (i >= w.size()) return def;
    char* end = nullptr;
    const double v = std::strtod(w[i].c_str(), &end);
    return end == w[i].c_str() || !std::isfinite(v) ? def : std::clamp(v, -2e9, 2e9);  // a damaged file: still fits a whole number
  }
  const Node* kid(const char* n) const { for (auto& k : kids) if (k.is(n)) return &k; return nullptr; }
  double val(const char* n, size_t i, double def = 0) const { const Node* k = kid(n); return k ? k->num(i, def) : def; }
};

std::vector<std::string> words(const std::string& l) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < l.size()) {
    if (l[i] == ' ' || l[i] == '\t' || l[i] == '\r') { ++i; continue; }
    if (l[i] == '"' || l[i] == '\'' || l[i] == '`') {
      const size_t e = l.find(l[i], i + 1), n = e == std::string::npos ? l.size() : e;
      out.push_back(l.substr(i + 1, n - i - 1));
      i = n + 1;
      continue;
    }
    size_t e = i;
    while (e < l.size() && l[e] != ' ' && l[e] != '\t' && l[e] != '\r') ++e;
    out.push_back(l.substr(i, e - i));
    i = e;
  }
  return out;
}

bool parse(const std::string& text, Node& root) {
  std::vector<Node*> open;
  size_t at = 0;
  while (at < text.size()) {
    size_t e = text.find('\n', at);
    if (e == std::string::npos) e = text.size();
    size_t a = at;
    while (a < e && (text[a] == ' ' || text[a] == '\t')) ++a;
    std::string l = text.substr(a, e - a);
    at = e + 1;
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    if (l.empty()) continue;
    if (l == ">") {
      if (open.empty()) return false;
      open.pop_back();
      if (open.empty()) return true;
      continue;
    }
    if (l[0] == '<') {
      if (open.size() > 60) return false;
      if (open.empty()) { root = Node(); root.w = words(l.substr(1)); root.block = true; open.push_back(&root); continue; }
      open.back()->kids.emplace_back();
      Node& n = open.back()->kids.back();
      n.w = words(l.substr(1));
      n.block = true;
      open.push_back(&n);
    } else if (open.empty()) return false;
    else { open.back()->kids.emplace_back(); open.back()->kids.back().w = words(l); }
  }
  return false;
}

std::string base64(const std::string& s) {
  std::string out;
  uint32_t v = 0;
  int bits = 0;
  for (char ch : s) {
    const int d = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52 : ch == '+' ? 62 : ch == '/' ? 63 : -1;
    if (d < 0) break;
    v = v << 6 | (uint32_t)d;
    if ((bits += 6) >= 8) { bits -= 8; out.push_back((char)(v >> bits & 255)); }
  }
  return out;
}
uint32_t u32(const std::string& s, size_t at) { uint32_t v = 0; if (at + 4 <= s.size()) std::memcpy(&v, s.data() + at, 4); return v; }
double f64(const std::string& s, size_t at) { double v = 0; if (at + 8 <= s.size()) std::memcpy(&v, s.data() + at, 8); return std::isfinite(v) ? v : 0; }

// REAPER's fader (its SLIDER2DB): the level in dB at each hundredth of the way
const double kFader[101] = {-1000.0000, -114.0206, -95.9587, -85.3931, -77.8964, -72.0813, -67.3296, -63.3117, -59.8308, -56.7597, -54.0119,
-51.5255, -49.2547, -47.1649, -45.2291, -43.4259, -41.7379, -40.1511, -38.6537, -37.2360, -35.8896, -34.6074, -33.3832, -32.2119, -31.0887, -30.0095,
-28.9709, -27.9695, -27.0025, -26.0674, -25.1619, -24.2839, -23.4315, -22.6031, -21.7970, -21.0119, -20.2464, -19.4993, -18.7696, -18.0562, -17.3582,
-16.6747, -16.0048, -15.3480, -14.7034, -14.0704, -13.4483, -12.8367, -12.2350, -11.6427, -11.0593, -10.4845, -9.9177, -9.3586, -8.8068, -8.2621,
-7.7240, -7.1923, -6.6667, -6.1470, -5.6329, -5.1241, -4.6204, -4.1216, -3.6276, -3.1381, -2.6530, -2.1721, -1.6953, -1.2224, -0.7532, -0.2877,
0.1743, 0.6329, 1.0882, 1.5403, 1.9893, 2.4353, 2.8783, 3.3184, 3.7558, 4.1905, 4.6225, 5.0520, 5.4789, 5.9033, 6.3253, 6.7449, 7.1622, 7.5771,
7.9899, 8.4004, 8.8087, 9.2148, 9.6189, 10.0208, 10.4207, 10.8185, 11.2143, 11.6082, 12.0000};
double faderGain(double n) {
  if (n <= 0) return 0;
  const double x = std::min(n, 1.0) * 100;
  const int i = std::min(99, (int)x);
  if (i == 0) return std::pow(10, kFader[1] / 20) * x;
  return std::pow(10, (kFader[i] + (kFader[i + 1] - kFader[i]) * (x - i)) / 20);
}
double faderPlace(double g) {
  double a = 0, b = 1;
  if (g <= 0) return 0;
  for (int i = 0; i < 40; ++i) { const double m = (a + b) / 2; (faderGain(m) < g ? a : b) = m; }
  return (a + b) / 2;
}
// a Bezier dot of an envelope: its two handles stand at (1/4, 1/8) and (3/4, 7/8), and tension takes both to a corner
double bent(double tension, double x) {
  const double c = std::clamp(tension, -1.0, 1.0), w = std::fabs(c), tx = c > 0 ? 1 : 0, ty = 1 - tx;
  const double x1 = 0.25 + w * (tx - 0.25), y1 = 0.125 + w * (ty - 0.125), x2 = 0.75 + w * (tx - 0.75), y2 = 0.875 + w * (ty - 0.875);
  double a = 0, b = 1;
  auto on = [](double s, double p, double q) { return 3 * (1 - s) * (1 - s) * s * p + 3 * (1 - s) * s * s * q + s * s * s; };
  for (int i = 0; i < 40; ++i) { const double m = (a + b) / 2; (on(m, x1, x2) < x ? a : b) = m; }
  return on((a + b) / 2, y1, y2);
}
double shaped(int shape, double tension, double x) {
  switch (shape) {
    case 2: return x * x * (3 - 2 * x);
    case 3: return 1 - std::pow(1 - x, 3);
    case 4: return x * x * x;
    case 5: return bent(tension, x);
    default: return x;
  }
}

struct Reader {
  Project& P;
  bool deep;
  double bps = 2;
  struct Tempo { double sec, bpm, beat; bool ramp; int sig = 0; };
  std::vector<Tempo> tempo;
  song::TempoMap songTempo;
  bool mac = true;
  size_t panned = 0, takeFx = 0, clipEnv = 0, laws = 0, widths = 0, sidechains = 0, busses = 0, reversed = 0, folderItems = 0;

  double beats(double sec) const {
    size_t i = tempo.size() - 1;
    while (i > 0 && tempo[i].sec > sec) --i;
    const Tempo& a = tempo[i];
    const double t = sec - a.sec;
    if (a.ramp && i + 1 < tempo.size()) return a.beat + (a.bpm + (tempo[i + 1].bpm - a.bpm) * t / (tempo[i + 1].sec - a.sec) / 2) * t / 60;
    return a.beat + t * a.bpm / 60;
  }
  void tempoMap(const Node& root) {
    P.bpm = std::clamp(root.val("TEMPO", 1, 120), 20.0, 999.0);
    P.sigN = std::clamp((int)root.val("TEMPO", 2, 4), 1, 64);
    P.sigD = std::clamp((int)root.val("TEMPO", 3, 4), 1, 64);
    tempo = {{0, P.bpm, 0, false}};
    std::vector<Tempo> points;
    if (const Node* e = root.kid("TEMPOENVEX")) {
      for (auto& k : e->kids) if (k.is("PT"))
        points.push_back({std::max(0.0, k.num(1)), std::clamp(k.num(2, 120), 20.0, 999.0), 0, k.num(3) == 0, (int)k.num(4)});
    }
    std::stable_sort(points.begin(), points.end(), [](const Tempo& a, const Tempo& b) { return a.sec < b.sec; });
    for (const Tempo& q : points) {
      Tempo& last = tempo.back();
      if (q.sec <= last.sec + 1e-9) {
        last.bpm = q.bpm;
        last.ramp = q.ramp;
        if (q.sig > 0) last.sig = q.sig;
      } else tempo.push_back(q);
    }
    std::vector<song::TempoPt> changes;
    for (size_t i = 0; i < tempo.size(); ++i) {
      Tempo& q = tempo[i];
      if (i > 0) {
        const Tempo& a = tempo[i - 1];
        q.beat = a.beat + (q.sec - a.sec) * (a.ramp ? (a.bpm + q.bpm) / 2 : a.bpm) / 60;
        P.tempo.push_back({q.beat, q.bpm, q.ramp});
        changes.push_back({q.beat, q.bpm, q.ramp});
      }
      if (q.sig > 0) {
        const int n = std::clamp(q.sig & 0xffff, 1, 64), d = std::clamp(q.sig >> 16, 1, 64);
        if (i == 0) { P.sigN = n; P.sigD = d; }
        else P.sigs.push_back({q.beat, n, d});
      }
    }
    P.bpm = tempo[0].bpm;
    P.tempoRamp0 = tempo[0].ramp;
    songTempo.set(P.bpm, P.tempoRamp0, std::move(changes));
    bps = P.bpm / 60;
  }

  // ---- envelopes
  bool envelope(const Node& E, const std::string& target, std::vector<FAuto>& out, double times = 1) {
    if (const Node* act = E.kid("ACT"); act && act->num(1, 1) == 0) return false;
    const bool vol = target == "vol", dial = vol && E.val("VOLTYPE", 1) == 1;
    struct Dot { double b, v; int shape; double tension; };
    std::vector<Dot> q;
    for (auto& k : E.kids) if (k.is("PT")) {
      double v = k.num(2);
      if (target == "pan") v = -v;
      if (vol) v *= times;
      if (dial) v = faderPlace(v);
      q.push_back({beats(std::max(0.0, k.num(1))), v, (int)k.num(3), k.num(7)});
    }
    if (q.empty()) return false;
    std::stable_sort(q.begin(), q.end(), [](const Dot& a, const Dot& b) { return a.b < b.b; });
    FAuto a;
    a.target = target;
    for (size_t i = 0; i < q.size(); ++i) {
      a.pts.push_back({q[i].b, q[i].v, q[i].shape == 1});
      if (q[i].shape < 2 || i + 1 == q.size() || q[i + 1].b - q[i].b < 1 / 32.0 || q[i].v == q[i + 1].v) continue;
      const int n = (int)std::clamp((q[i + 1].b - q[i].b) * 16, 12.0, 48.0);
      for (int k = 1; k < n; ++k) { const double x = (double)k / n; a.pts.push_back({q[i].b + x * (q[i + 1].b - q[i].b), q[i].v + shaped(q[i].shape, q[i].tension, x) * (q[i + 1].v - q[i].v), false}); }
    }
    if (dial) a.conv = faderGain;
    out.push_back(std::move(a));
    return true;
  }

  // ---- effects
  static std::string bytesOf(const Node& n) {
    std::string out;
    for (auto& k : n.kids) if (!k.block && k.w.size() == 1) out += base64(k.w[0]);
    return out;
  }
  // a VST block: a head (id, mark, pins, the length of what follows), the settings, and the preset's name
  static void state(const Node& n, bool vst3, FDevice& d) {
    const std::string all = bytesOf(n);
    const uint32_t mark = u32(all, 4);
    if (all.size() < 24 || (mark & 0xfffffff0u) != 0xfeed5ee0u) return;
    size_t at = 8;
    at += 4 + 8 * (size_t)std::min<uint32_t>(u32(all, at), 512);
    at += 4 + 8 * (size_t)std::min<uint32_t>(u32(all, at), 512);
    const size_t len = u32(all, at);
    at += 12;
    if (len == 0 || at + len > all.size()) return;
    const std::string s = all.substr(at, len);
    if (!vst3) { d.plugState = s; return; }
    const size_t a = u32(s, 0);
    if (a + 8 > s.size()) return;
    d.plugState = s.substr(8, a);
    if (const size_t b = u32(s, 8 + a); a + 16 + b <= s.size()) d.plugControl = s.substr(16 + a, b);
  }
  void effects(const Node& chain, std::vector<FDevice>& out, std::vector<FAuto>& autos) {
    bool on = true;
    for (auto& k : chain.kids) {
      if (k.is("BYPASS")) { on = k.num(1) == 0 && k.num(2) == 0; continue; }
      if (k.is("PARMENV") && !out.empty()) {
        const std::string id = k.str(1);
        const size_t colon = id.find(':');
        FDevice& d = out.back();
        const std::string pid = colon == std::string::npos ? "" : id.substr(colon + 1);
        if (pid.empty() || pid.find_first_not_of("0123456789") != std::string::npos) { envelope(k, "?" + id, autos); continue; }
        const std::string key = "p" + pid, target = "fx" + std::to_string(autos.size()) + ":" + key + ":" + std::to_string((size_t)(uintptr_t)&k);
        if (envelope(k, target, autos)) d.knob[target] = key;
        continue;
      }
      if (!k.block || (!k.is("VST") && !k.is("AU") && !k.is("CLAP") && !k.is("JS") && !k.is("DX") && !k.is("LV2"))) continue;
      FDevice d;
      d.on = on;
      const std::string title = k.str(1);  // "VST3i: Serum (Xfer Records)"
      const size_t c = title.find(": ");
      const std::string how = c == std::string::npos ? "" : title.substr(0, c);
      d.name = c == std::string::npos ? title : title.substr(c + 2);
      const std::string full = d.name;
      if (const size_t p = d.name.rfind(" ("); p != std::string::npos && p > 0) d.name.resize(p);
      d.instrument = !how.empty() && how.back() == 'i';
      if (k.is("JS")) { d.kind = "reaper:JS"; out.push_back(std::move(d)); continue; }
      if (k.is("CLAP")) {
        d.plugFormat = "clap";
        d.plugId = k.str(2);
        if (deep) for (auto& s : k.kids) if (s.is("STATE")) d.plugState = bytesOf(s);
      } else if (k.is("AU")) {
        d.plugFormat = "au";  // found by its name; its settings are not read yet
        d.text["state"] = "unread";
      } else {
        const std::string id = k.str(5);
        const size_t v3 = id.find('{');
        d.plugFormat = v3 != std::string::npos ? "vst3" : "vst2";
        if (v3 != std::string::npos) d.plugId = id.substr(v3 + 1, id.find('}') == std::string::npos ? std::string::npos : id.find('}') - v3 - 1);
        else d.plugId = id.substr(0, id.find('<'));
        const std::string file = lower(k.str(2));
        if (file.rfind("rea", 0) == 0 && full.find("(Cockos)") != std::string::npos) {
          d.kind = "reaper:" + d.name;
          FDevice raw;
          state(k, false, raw);
          own(raw.plugState, d);
          d.plugFormat.clear();
          out.push_back(std::move(d));
          continue;
        }
        if (deep) state(k, v3 != std::string::npos, d);
        if (v3 == std::string::npos && !d.plugState.empty()) d.plugState = vst2Bank(vst2Code(d.plugId), 1, d.plugState);
      }
      d.kind = "daw:plugin";
      out.push_back(std::move(d));
    }
  }
  static void own(const std::string& s, FDevice& d) {  // REAPER's own effects
    if (d.name == "ReaEQ" && s.size() >= 8) {
      const size_t n = std::min<uint32_t>(u32(s, 4), 64);
      size_t at = 8;
      for (size_t i = 0; i < n && at + 33 <= s.size(); ++i, at += 33) {
        const std::string p = "Bands." + std::to_string(i) + "/";
        d.num[p + "Type"] = u32(s, at);
        d.num[p + "On"] = u32(s, at + 4);
        d.num[p + "Freq"] = f64(s, at + 8);
        d.num[p + "Gain"] = f64(s, at + 16);
        d.num[p + "Bw"] = f64(s, at + 24);
      }
      d.num["Bands"] = (double)n;
      d.num["Out"] = at + 16 <= s.size() ? f64(s, at + 8) : 1;
    }
  }

  // ---- items
  std::string sound(const std::string& file, std::string& name) {
    const std::string slash = [&] { std::string x = file; std::replace(x.begin(), x.end(), '\\', '/'); return x; }();
    name = slash.substr(slash.rfind('/') + 1);
    if (!deep || file.empty()) return "";
    std::error_code ec;
    const fs::path here = fs::u8path(P.folder);
    for (const fs::path& p : {fs::u8path(slash), here / fs::u8path(slash), here / fs::u8path(name), here / "Media" / fs::u8path(name), here / "Audio" / fs::u8path(name)})
      if (p.is_absolute() && fs::is_regular_file(p, ec)) return U(p.lexically_normal());
    return "";
  }
  void notes(const Node& src, FClip& c, double& len) {
    double ppq = 960, tick = 0;
    std::map<int, std::vector<size_t>> down;
    for (auto& k : src.kids) {
      if (k.is("HASDATA")) { ppq = std::max(1.0, k.num(2, 960)); continue; }
      if (k.is("X") || k.is("x") || k.is("Xm") || k.is("xm")) { tick += k.num(1); continue; }
      if (!k.is("E") && !k.is("e") && !k.is("Em") && !k.is("em")) continue;
      tick += k.num(1);
      if (!deep) continue;
      auto hex = [&](size_t i) { return (int)std::strtol(k.str(i).c_str(), nullptr, 16); };
      const int st = hex(2) & 0xf0, a = std::clamp(hex(3), 0, 127), b = std::clamp(hex(4), 0, 127), key = (hex(2) & 15) << 8 | a;
      const double at = tick / ppq;
      if (st == 0x90 && b > 0) {
        FNote n;
        n.s = at;
        n.l = 0.25;
        n.p = a;
        n.v = b / 127.0;
        n.mute = k.w[0].size() > 1;
        down[key].push_back(c.notes.size());
        c.notes.push_back(n);
      } else if (st == 0x80 || st == 0x90) {
        if (auto& q = down[key]; !q.empty()) { c.notes[q.front()].l = std::max(1 / 128.0, at - c.notes[q.front()].s); q.erase(q.begin()); }
      } else if (st == 0xb0 && a < 120) c.ccs[std::to_string(a)].push_back({at, b / 127.0, true});
      else if (st == 0xe0) c.ccs["pb"].push_back({at, std::clamp((a | b << 7) / 16383.0, 0.0, 1.0), true});
    }
    for (auto& [key, q] : down) for (size_t i : q) c.notes[i].l = std::max(1 / 128.0, tick / ppq - c.notes[i].s);
    len = tick / ppq;
  }
  void item(const Node& n, std::vector<FClip>& out) {
    // the takes: the first lies in the item itself, each TAKE opens the next; the chosen one plays
    std::vector<std::vector<const Node*>> takes(1);
    size_t sel = 0;
    for (auto& k : n.kids) {
      if (k.is("TAKE")) { if (k.str(1) == "SEL") sel = takes.size(); takes.emplace_back(); continue; }
      takes.back().push_back(&k);
    }
    auto find = [&](const char* name) -> const Node* { for (const Node* k : takes[sel]) if (k->is(name)) return k; return nullptr; };
    const Node *src = find("SOURCE"), *rate = find("PLAYRATE"), *nm = find("NAME"), *vp = find(sel ? "TAKEVOLPAN" : "VOLPAN"), *so = find("SOFFS");
    if (!src) return;
    const double pos = n.val("POSITION", 1), length = n.val("LENGTH", 1);
    FClip c;
    c.start = beats(pos);
    c.len = beats(pos + length) - c.start;
    if (c.len < 1 / 128.0) return;
    c.name = nm ? nm->str(1) : "";
    c.mute = n.val("MUTE", 1) != 0;
    const double r = std::clamp(rate ? rate->num(1, 1) : 1, 0.01, 100.0);
    const double from = so ? so->num(1) : 0;
    double sectionStart = 0, sectionLen = 0;
    bool back = false;
    // The outer section sets the repeat length, and its start is relative to the source it wraps.
    if (src->str(1) == "SECTION") sectionLen = src->val("LENGTH", 1);
    while (src && src->str(1) == "SECTION") {
      sectionStart += src->val("STARTPOS", 1);
      back = back || src->val("MODE", 1) >= 2;
      src = src->kid("SOURCE");
    }
    if (!src) return;
    const bool loops = n.val("LOOP", 1, 1) != 0;
    c.midi = src->str(1) == "MIDI" || src->str(1) == "MIDIPOOL";
    if (c.midi) {
      double len = 0;
      notes(*src, c, len);
      if (std::fabs(r - 1) > 1e-6) { for (FNote& q : c.notes) { q.s /= r; q.l /= r; } for (auto& [k, v] : c.ccs) for (auto& q : v) q.b /= r; len /= r; }
      c.off = (sectionStart + from) * bps / r;
      if (loops && len > 1 / 64.0 && c.off + c.len > len + 1e-6) { c.loop = true; c.loopA = 0; c.loopB = len; c.off = std::fmod(std::fmod(c.off, len) + len, len); }
      out.push_back(std::move(c));
      return;
    }
    const Node* f = src->kid("FILE");
    c.file = sound(f ? f->str(1) : "", c.fileName);
    if (c.fileName.empty()) return;
    if (c.name.empty()) c.name = c.fileName;
    if (back) ++reversed;
    c.gain = std::clamp((n.kid("VOLPAN") ? n.val("VOLPAN", 1, 1) : 1) * std::fabs(vp ? vp->num(sel ? 2 : 3, 1) : 1), 0.0, 8.0);
    if (vp && std::fabs(vp->num(sel ? 1 : 2)) > 1e-4) ++panned;
    const bool keep = rate ? rate->num(2, 1) != 0 : true;
    c.pitch = rate ? rate->num(3) : 0;
    const double sec = bps / r;  // a second of the recording, in beats of the clip
    if (std::fabs(r - 1) > 1e-6 || std::fabs(c.pitch) > 0.005) {
      c.warped = true;
      c.warpMode = keep || std::fabs(c.pitch) > 0.005 ? "cx" : "pitch";
      c.warp = {{0, 0}, {1, sec}};
      c.pitchOnly = true;
      if (!keep) c.pitch += 12 * std::log2(r) * (c.warpMode == "cx" ? 1 : 0);
    }
    c.off = (sectionStart + from) * sec;
    files::WavInfo wav;
    double whole = sectionLen;
    if (whole <= 0 && loops && deep && !c.file.empty() && files::wavInfo(c.file, wav)) whole = wav.secs;
    if (loops && whole > 0 && (from >= whole || from + length * r > whole + 1e-6)) {
      c.loop = true;
      c.loopA = sectionStart * sec;
      c.loopB = (sectionStart + whole) * sec;
      c.off = (sectionStart + std::fmod(std::fmod(from, whole) + whole, whole)) * sec;
    }
    const double lead = std::max(0.0, -c.off / bps);
    if (lead > 0) {
      const double start = beats(pos + lead);
      c.len -= start - c.start;
      if (c.len <= 0) return;
      c.start = start;
      c.off = 0;
    }
    const double end = c.start + c.len;
    auto fade = [&](const char* name, double& len, al::FadeS& s, double way) {
      const Node* q = n.kid(name);
      if (!q) return;
      const double fadeSec = std::clamp(std::max(q->num(2), q->num(3)), 0.0, length);
      // The destination interpolates tempo over beats. Convert the fade's seconds using that clock.
      const double edge = way > 0 ? c.start : end;
      const double duration = way > 0 ? std::max(0.0, fadeSec - lead) : std::min(fadeSec, length - lead);
      len = std::clamp(way * (songTempo.beatOf(songTempo.secOf(edge) + way * duration) - edge), 0.0, c.len);
      double shape = q->num(4, q->num(1));
      s = al::FadeS::reaper(shape > 5.05 ? 6 : (int)shape, q->num(6) * way);
    };
    fade("FADEIN", c.fi, c.fiS, 1);
    fade("FADEOUT", c.fo, c.foS, -1);
    for (const Node* k : takes[sel]) { if (k->is("TAKEFX")) ++takeFx; if (k->is("VOLENV") || k->is("PANENV") || k->is("PITCHENV") || k->is("MUTEENV")) ++clipEnv; }
    out.push_back(std::move(c));
  }

  // ---- tracks
  uint32_t color(double v) const {
    const uint32_t c = (uint32_t)(int64_t)v;
    if (!(c & 0x1000000)) return 0;
    return mac ? 0xff000000u | (c & 0xffffff) : 0xff000000u | (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff);
  }
  bool run(const Node& root, std::string& err) {
    mac = root.str(2).find("win") == std::string::npos && root.str(2).find("x64") != 0 && root.str(2).find("/x64") == std::string::npos;
    tempoMap(root);
    std::vector<const Node*> list;
    for (auto& k : root.kids) if (k.block && k.is("TRACK")) list.push_back(&k);
    if (list.empty()) { err = "has no tracks"; return false; }
    struct Send { int from, to; double vol; bool pre, off; };
    std::vector<Send> sends;
    std::vector<int> parent(list.size(), -1);
    std::vector<bool> folder(list.size(), false), items(list.size(), false);
    std::vector<int> open;
    for (size_t i = 0; i < list.size(); ++i) {
      const Node& t = *list[i];
      if (!open.empty()) parent[i] = open.back();
      for (auto& k : t.kids) {
        if (k.is("ITEM")) items[i] = true;
        if (k.is("AUXRECV")) {
          const Send s{(int)k.num(1, -1), (int)i, std::max(0.0, k.num(3, 1)), k.num(2) != 0, k.num(5) != 0};
          if ((int)k.num(9) >= 2) { ++sidechains; continue; }  // into channels 3 and 4: a sidechain
          if (s.from >= 0 && s.from < (int)list.size() && s.from != s.to && !s.off) sends.push_back(s);
        }
      }
      if (const Node* b = t.kid("ISBUS")) {
        if (b->num(1) == 1) { folder[i] = true; open.push_back((int)i); }
        else if (b->num(1) == 2) for (int n = (int)-b->num(2, -1); n > 0 && !open.empty(); --n) open.pop_back();
      }
    }
    std::vector<bool> bus(list.size(), false);
    for (auto& s : sends) if (!folder[s.to] && !items[s.to]) bus[s.to] = true; else ++busses;
    // the order here: the tracks, then those that others send to
    std::vector<int> order, place(list.size());
    for (size_t i = 0; i < list.size(); ++i) if (!bus[i]) order.push_back((int)i);
    const size_t firstBus = order.size();
    for (size_t i = 0; i < list.size(); ++i) if (bus[i]) order.push_back((int)i);
    for (size_t i = 0; i < order.size(); ++i) place[order[i]] = (int)i;
    std::vector<FTrack> inFolders;
    for (int src : order) {
      const Node& n = *list[src];
      FTrack t;
      t.id = "rpp" + std::to_string(src);
      const Node* nm = n.kid("NAME");
      t.name = nm ? nm->str(1) : "";
      if (t.name.empty()) t.name = "Track " + std::to_string(src + 1);
      t.color = color(n.val("PEAKCOL", 1));
      t.vol = std::max(0.0, n.val("VOLPAN", 1, 1));
      t.pan = std::clamp(n.val("VOLPAN", 2), -1.0, 1.0);
      if (n.val("VOLPAN", 3, -1) > 0 && std::fabs(n.val("VOLPAN", 3) - 1) > 1e-3) ++laws;
      if (std::fabs(n.val("VOLPAN", 5, 1) - 1) > 1e-3) ++widths;
      t.mute = n.val("MUTESOLO", 1) != 0;
      t.solo = n.val("MUTESOLO", 2) != 0;
      if (parent[src] >= 0) t.parent = place[parent[src]];
      t.sends.assign(order.size() - firstBus, 0);
      t.sendPre.assign(t.sends.size(), false);
      int only = -1, count = 0;
      for (auto& s : sends) if (s.from == src) {
        ++count;
        only = s.to;
        if (bus[s.to]) { t.sends[(size_t)place[s.to] - firstBus] = std::min(1.0, s.vol); t.sendPre[(size_t)place[s.to] - firstBus] = s.pre; }
      }
      if (n.val("MAINSEND", 1, 1) == 0 && count == 1) {  // it plays into another track, not into the Master
        t.out = place[only];
        if (bus[only]) t.sends[(size_t)place[only] - firstBus] = 0;
      }
      for (auto& k : n.kids) {
        if (k.is("FXCHAIN")) effects(k, t.devices, t.autos);
        else if (k.is("ITEM")) item(k, t.clips);
        else if (k.is("VOLENV2")) envelope(k, "vol", t.autos, t.vol);
        else if (k.is("PANENV2")) envelope(k, "pan", t.autos);
      }
      bool plays = false, midi = false;
      for (auto& c : t.clips) (c.midi ? midi : plays) = true;
      const bool inst = std::any_of(t.devices.begin(), t.devices.end(), [](const FDevice& d) { return d.instrument; });
      t.kind = bus[src] ? FTrack::Return : folder[src] ? FTrack::Group : (midi || inst) && !plays ? FTrack::Midi : FTrack::Audio;
      if (folder[src] && !t.clips.empty()) {  // a folder with clips of its own: they lie on a track inside it
        FTrack in;
        in.kind = midi && !plays ? FTrack::Midi : FTrack::Audio;
        in.id = t.id + "in";
        in.name = t.name;
        in.color = t.color;
        in.parent = place[src];
        in.clips = std::move(t.clips);
        in.sends.assign(t.sends.size(), 0);
        in.sendPre.assign(t.sends.size(), false);
        t.clips.clear();
        for (auto d = t.devices.begin(); d != t.devices.end();) if (d->instrument) { in.devices.push_back(std::move(*d)); d = t.devices.erase(d); } else ++d;
        inFolders.push_back(std::move(in));
        ++folderItems;
      }
      P.tracks.push_back(std::move(t));
    }
    if (!inFolders.empty()) {  // in before the first bus: what points at a bus moves on
      const int by = (int)inFolders.size(), edge = (int)firstBus;
      for (auto& t : P.tracks) { if (t.parent >= edge) t.parent += by; if (t.out >= edge) t.out += by; }
      P.tracks.insert(P.tracks.begin() + edge, std::make_move_iterator(inFolders.begin()), std::make_move_iterator(inFolders.end()));
    }
    P.masterVol = std::clamp(root.val("MASTER_VOLUME", 1, 1), 0.0, 4.0);
    if (const Node* fx = root.kid("MASTERFXLIST")) effects(*fx, P.masterDevices, P.masterAutos);
    std::map<int, bool> regions;
    for (auto& k : root.kids) if (k.is("MARKER")) {
      const bool region = (int)k.num(4) & 1;
      if (region && regions[(int)k.num(1)]) { regions[(int)k.num(1)] = false; continue; }  // where it ends
      if (region) regions[(int)k.num(1)] = true;
      P.markers.push_back({beats(std::max(0.0, k.num(2))), k.str(3), color(k.num(5))});
    }
    std::stable_sort(P.markers.begin(), P.markers.end(), [](const FMarker& a, const FMarker& b) { return a.b < b.b; });
    P.loopOn = root.val("LOOP", 1) != 0;
    P.loopA = beats(root.val("SELECTION", 1));
    P.loopB = beats(root.val("SELECTION", 2));
    if (const double law = root.val("PANLAW", 1, 1); std::fabs(law - 1) > 1e-3) ++laws;
    auto many = [](size_t n, const char* one, const char* more) { return std::to_string(n) + " " + (n == 1 ? one : more); };
    if (panned) P.notes.push_back("Pan of " + many(panned, "item", "items"));
    if (takeFx) P.notes.push_back("Effects on " + many(takeFx, "item", "items"));
    if (clipEnv) P.notes.push_back(many(clipEnv, "item envelope", "item envelopes"));
    if (reversed) P.notes.push_back(many(reversed, "reversed item plays forwards", "reversed items play forwards"));
    if (laws) P.notes.push_back("Pan law other than 0 dB: check level");
    if (widths) P.notes.push_back("Stereo width of " + many(widths, "track", "tracks"));
    if (sidechains) P.notes.push_back(many(sidechains, "sidechain send", "sidechain sends"));
    if (busses) P.notes.push_back(many(busses, "send into a track with clips", "sends into tracks with clips"));
    return true;
  }
};
}  // namespace

bool isReaperProject(const std::string& path) { return lower(U(fs::u8path(path).extension())) == ".rpp"; }

bool readReaper(const std::string& path, Project& out, std::string& err, bool deep) {
  out = Project();
  const fs::path file = fs::u8path(path);
  std::ifstream in(file, std::ios::binary);
  if (!in) { err = "cannot be read"; return false; }
  const std::string text((std::istreambuf_iterator<char>(in)), {});
  if (text.find("<REAPER_PROJECT") == std::string::npos) { err = "is not a REAPER project"; return false; }
  Node root;
  if (!parse(text, root) || !root.is("REAPER_PROJECT")) { err = "is damaged"; return false; }
  const std::string v = root.str(2);
  out.app = "REAPER " + v.substr(0, v.find('/'));
  out.name = U(file.stem());
  out.file = path;
  out.folder = U(fs::absolute(file).parent_path());
  out.panLaw = 2;  // the other side goes down, this one stays
  Reader r{out, deep};
  return r.run(root, err);
}

}  // namespace fn::imports
