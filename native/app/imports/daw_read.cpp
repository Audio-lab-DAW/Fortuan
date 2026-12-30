// Fortuan Native: reads a .dawproject (see daw_read.h). Format: github.com/bitwig/dawproject (Project.xsd, MIT).
// The format counts time in beats or seconds; whoever names no unit takes the one around it (Unit::in).
#include "imports/daw_read.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <unordered_map>

#include "edits.h"
#include "imports/plug_state.h"
#include "rest/dawproject.h"  // the XML reader
#include "song/tempo.h"
#include "zip.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {
using rest::XmlNode;

std::string U(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
bool yes(const std::string& v) { return v == "true" || v == "1"; }
std::string many(size_t n, const char* one, const char* more) { return std::to_string(n) + " " + (n == 1 ? one : more); }

uint32_t colorOf(const std::string& s) {
  if (s.size() < 7 || s[0] != '#') return 0;
  char* e = nullptr;
  const std::string six = s.substr(1, 6);
  const unsigned long v = std::strtoul(six.c_str(), &e, 16);
  return e && !*e ? 0xff000000u | (uint32_t)v : 0;
}
// a level in the unit the file names, as a gain
double gainOf(double v, const std::string& unit) {
  if (unit == "decibel") return v <= -100 ? 0 : std::pow(10, v / 20);
  return std::max(0.0, unit == "percent" ? v / 100 : v);
}
double panOf(double v, const std::string& unit, double lo, double hi) {
  if (unit == "normalized") { lo = 0; hi = 1; }
  else if (unit == "percent") { lo = -100; hi = 100; }
  return std::clamp((v - lo) / std::max(1e-9, hi - lo) * 2 - 1, -1.0, 1.0);
}

const char* const kTimelines[] = {"Lanes", "Notes", "Clips", "Warps", "Audio", "Video", "Points", "ClipSlot", "Markers", "markers"};
bool isTimeline(const std::string& n) { for (const char* k : kTimelines) if (n == k) return true; return false; }

const uint32_t kZipEnd = 0x06054b50, kZipEntry = 0x02014b50, kZipLocal = 0x04034b50;  // colour: none, the marks of a ZIP's parts

// project.xml out of the ZIP without reading its sounds (a list of tracks in the Files tab). false: read the whole file
bool xmlOnly(const std::string& path, std::string& xml) {
  std::ifstream f(fs::u8path(path), std::ios::binary | std::ios::ate);
  if (!f) return false;
  const uint64_t size = (uint64_t)f.tellg(), tail = std::min<uint64_t>(size, 65557);
  auto read = [&](uint64_t at, uint64_t n, std::string& out) {
    if (at > size || n > size - at) return false;
    out.resize((size_t)n);
    return (bool)f.seekg((std::streamoff)at).read(out.data(), (std::streamsize)n);
  };
  std::string b, dir, head, packed;
  if (tail < 22 || !read(size - tail, tail, b)) return false;
  size_t e = b.size() - 22 + 1;
  while (e-- > 0) if (fm::zip::rd32(b.data() + e) == kZipEnd) break;
  if (e == (size_t)-1) return false;
  const uint32_t len = fm::zip::rd32(b.data() + e + 12), at = fm::zip::rd32(b.data() + e + 16);
  if (at == 0xFFFFFFFFu || len > (64u << 20) || !read(at, len, dir)) return false;
  for (size_t p = 0; p + 46 <= dir.size() && fm::zip::rd32(dir.data() + p) == kZipEntry;) {
    const char* h = dir.data() + p;
    const size_t nl = fm::zip::rd16(h + 28), next = 46 + nl + fm::zip::rd16(h + 30) + fm::zip::rd16(h + 32);
    if (p + next > dir.size()) return false;
    if (std::string_view(h + 46, nl) == "project.xml") {
      const uint32_t packedLen = fm::zip::rd32(h + 20), whole = fm::zip::rd32(h + 24), local = fm::zip::rd32(h + 42);
      if (whole > (256u << 20) || !read(local, 30, head) || fm::zip::rd32(head.data()) != kZipLocal) return false;
      if (!read((uint64_t)local + 30 + fm::zip::rd16(head.data() + 26) + fm::zip::rd16(head.data() + 28), packedLen, packed)) return false;
      if (fm::zip::rd16(h + 10) == 0) { xml = packed; return true; }
      return fm::zip::rd16(h + 10) == 8 && fm::zip::inflateRaw(packed, whole, xml);
    }
    p += next;
  }
  return false;
}

struct Piece { double start = 0, len = 4, off = 0; };  // content beats [off, off + len) play from `start`

struct Reader {
  Project& P;
  bool deep;
  bool bitwig = false;  // Bitwig writes timbre as -1 .. 1 (unit "linear"), its middle is 0
  fm::zip::Reader* zip = nullptr;
  const XmlNode* root = nullptr;
  song::TempoMap map;
  double bps = 2;  // beats a second at the first tempo
  std::unordered_map<std::string, const XmlNode*> byId;
  std::unordered_map<std::string, int> byTrack, byChannel;  // the file's ids -> our tracks; the Master is -1
  struct Param { int track = 0; std::string target; std::function<double(double)> conv; const XmlNode* node = nullptr; };
  std::unordered_map<std::string, Param> params;
  std::unordered_map<std::string, std::string> unpacked;    // a file in the ZIP -> where it was put
  std::string tempoId;
  std::set<std::string> seen;
  size_t video = 0, other = 0, otherAuto = 0, vcas = 0, expr = 0, slotsLost = 0, lines = 0;

  double beats(double t, bool sec) const { return !sec ? t : map.beatOf(std::max(0.0, t)); }
  static bool in(const XmlNode& n, bool around, const char* key = "timeUnit") { const std::string u = n.attr(key); return u.empty() ? around : u == "seconds"; }

  void index(const XmlNode& n) {
    if (const std::string id = n.attr("id"); !id.empty()) byId.emplace(id, &n);
    for (auto& k : n.kids) index(k);
  }

  // ------------------------------------------------------------ tempo
  void transport() {
    if (const XmlNode* tr = root->child("Transport")) {
      if (const XmlNode* t = tr->child("Tempo")) { P.bpm = std::clamp(t->num("value", 120), 20.0, 999.0); tempoId = t->attr("id"); }
      if (const XmlNode* t = tr->child("TimeSignature")) { P.sigN = std::clamp((int)t->num("numerator", 4), 1, 64); P.sigD = std::clamp((int)t->num("denominator", 4), 1, 64); }
    }
    // the tempo changes first: they say where a recording that plays at its own speed lies
    const XmlNode* ar = root->child("Arrangement");
    std::vector<song::TempoPt> pts;
    bool ramp0 = false;
    if (const XmlNode* A = ar ? ar->child("TempoAutomation") : nullptr) {
      const bool sec = in(*A, in(*ar, false));
      struct Q { double t, v; bool ramp; };
      std::vector<Q> q;
      for (auto& k : A->kids)
        if (k.name == "RealPoint") q.push_back({std::max(0.0, k.num("time")), std::clamp(k.num("value", P.bpm), 20.0, 999.0), k.attr("interpolation", "linear") != "hold"});
      std::stable_sort(q.begin(), q.end(), [](const Q& a, const Q& b) { return a.t < b.t; });
      if (sec) {  // seconds -> beats: each stretch by the tempo it has
        double at = 0, t = 0, v = q.empty() ? P.bpm : q[0].v;
        bool ramp = false;
        for (auto& k : q) {
          at += (k.t - t) * (ramp ? (v + k.v) / 2 : v) / 60;
          t = k.t;
          v = k.v;
          ramp = k.ramp;
          k.t = at;
        }
      }
      double first = P.bpm;
      for (auto& k : q) {
        if (k.t <= 1e-6) { first = k.v; ramp0 = k.ramp; continue; }
        pts.push_back({k.t, k.v, k.ramp, 0});
      }
      if (!pts.empty()) P.bpm = first;
    }
    map.set(P.bpm, ramp0, pts);
    bps = P.bpm / 60;
    P.tempoRamp0 = ramp0;
    for (auto& k : pts) P.tempo.push_back({k.b, k.bpm, k.ramp});
    if (!ar) return;
    if (const XmlNode* A = ar->child("TimeSignatureAutomation"))
      for (auto& q : A->kids) {
        if (q.name != "TimeSignaturePoint") continue;
        const double b = beats(q.num("time"), in(*A, in(*ar, false)));
        const int n = std::clamp((int)q.num("numerator", 4), 1, 64), d = std::clamp((int)q.num("denominator", 4), 1, 64);
        if (b <= 1e-6) { P.sigN = n; P.sigD = d; } else P.sigs.push_back({b, n, d});
      }
    if (const XmlNode* A = ar->child("Markers")) {
      for (auto& q : A->kids)
        if (q.name == "Marker") P.markers.push_back({std::max(0.0, beats(q.num("time"), in(*A, in(*ar, false)))), q.attr("name"), colorOf(q.attr("color"))});
      std::stable_sort(P.markers.begin(), P.markers.end(), [](const FMarker& a, const FMarker& b) { return a.b < b.b; });
    }
  }

  // ------------------------------------------------------------ devices
  std::string part(const XmlNode* file) {
    std::string data, e;
    const std::string p = file ? file->attr("path") : "";
    if (p.empty() || !zip || yes(file->attr("external"))) return "";
    return zip->get(p, (size_t)512 << 20, data, e) ? data : "";
  }
  // a plug-in's parameter counts 0 .. 1 here
  static std::function<double(double)> toOne(const XmlNode& q) {
    if (q.name == "EnumParameter") return [n = std::max(1.0, q.num("count", 2) - 1)](double v) { return v / n; };
    const std::string lo = q.attr("min"), hi = q.attr("max");
    if (q.attr("unit") == "normalized" || q.name == "BoolParameter" || lo.empty() || hi.empty()) return [](double v) { return v; };
    return [a = q.num("min"), d = std::max(1e-9, q.num("max", 1) - q.num("min"))](double v) { return (v - a) / d; };
  }
  FDevice device(const XmlNode& n, int track) {
    FDevice d;
    d.name = n.attr("deviceName", n.attr("name", n.name));
    const std::string role = n.attr("deviceRole");
    d.instrument = role == "instrument";
    d.noteEffect = role == "noteFX";
    if (const XmlNode* on = n.child("Enabled")) d.on = on->attr("value").empty() || yes(on->attr("value"));
    d.plugFormat = n.name == "Vst3Plugin" ? "vst3" : n.name == "ClapPlugin" ? "clap" : n.name == "Vst2Plugin" ? "vst2" : n.name == "AuPlugin" ? "au" : "";
    d.kind = "daw:" + (d.plugFormat.empty() ? n.name : "plugin");
    if (!d.plugFormat.empty()) {
      d.plugId = n.attr("deviceID");
      if (deep) {
        const std::string state = part(n.child("State"));
        readPlugState(state, d);
      }
      if (const XmlNode* L = n.child("Parameters"))
        for (auto& q : L->kids) {
          if (q.attr("parameterID").empty()) continue;
          const std::string key = "p" + std::to_string((uint32_t)(long long)q.num("parameterID"));  // the file writes it with a sign
          if (const std::string id = q.attr("id"); !id.empty()) { d.knob[id] = key; params[id] = {track, id, toOne(q), nullptr}; }
        }
      return d;
    }
    // the format's own devices: every number under its name, its unit beside it
    std::function<void(const XmlNode&, const std::string&)> read = [&](const XmlNode& x, const std::string& at) {
      int band = 0;
      for (auto& q : x.kids) {
        if (q.name == "Band") {
          const std::string b = "Band." + std::to_string(band++);
          d.text[b + "/type"] = q.attr("type", "bell");
          read(q, b + "/");
          continue;
        }
        if (q.attr("value").empty()) continue;
        const std::string v = q.attr("value"), name = at + q.name;
        d.num[name] = v == "true" ? 1 : v == "false" ? 0 : q.num("value");
        d.text[name + ".unit"] = q.attr("unit");
        if (const std::string id = q.attr("id"); !id.empty() && q.name != "Enabled") { d.knob[id] = name; params[id] = {track, id, nullptr, nullptr}; }
      }
    };
    read(n, "");
    return d;
  }

  // ------------------------------------------------------------ tracks: groups before what is in them, returns last
  struct Tr { const XmlNode* n; const XmlNode* ch; int parent; FTrack::Kind kind; };
  void structure() {
    std::vector<Tr> order, returns;
    std::string master;
    const XmlNode* masterCh = nullptr;
    std::function<void(const XmlNode&, int)> walk = [&](const XmlNode& t, int parent) {
      const XmlNode* ch = t.name == "Channel" ? &t : t.child("Channel");
      const std::string role = ch ? ch->attr("role") : "", ct = t.attr("contentType");
      const bool folder = t.child("Track") || ct == "tracks";
      if (role == "vca") { ++vcas; for (auto& k : t.kids) if (k.name == "Track") walk(k, parent); return; }
      if (role == "master" && !folder) { master = ch->attr("id"); masterCh = ch; if (const std::string id = t.attr("id"); !id.empty()) byTrack[id] = -1; return; }
      Tr r{&t, ch, parent, FTrack::Midi};
      bool plays = false;
      if (ch) if (const XmlNode* D = ch->child("Devices")) for (auto& d : D->kids) plays = plays || d.attr("deviceRole") == "instrument";
      r.kind = folder || role == "submix" ? FTrack::Group : role == "effect" ? FTrack::Return : ct.find("notes") != std::string::npos || plays ? FTrack::Midi : FTrack::Audio;
      if (r.kind == FTrack::Return) { r.parent = -1; returns.push_back(r); return; }
      const int me = (int)order.size();
      order.push_back(r);
      for (auto& k : t.kids) if (k.name == "Track") walk(k, me);
    };
    if (const XmlNode* S = root->child("Structure")) for (auto& t : S->kids) if (t.name == "Track" || t.name == "Channel") walk(t, -1);
    const int firstReturn = (int)order.size();
    order.insert(order.end(), returns.begin(), returns.end());
    for (size_t i = 0; i < order.size(); ++i) {
      if (const std::string id = order[i].n->attr("id"); !id.empty()) byTrack[id] = (int)i;
      if (order[i].ch) if (const std::string id = order[i].ch->attr("id"); !id.empty()) byChannel[id] = (int)i;
    }
    if (!master.empty()) byChannel[master] = -1;
    for (size_t i = 0; i < order.size(); ++i) {
      const Tr& r = order[i];
      const int me = (int)i;
      FTrack t;
      t.kind = r.kind;
      t.id = r.n->attr("id");
      t.name = r.n->attr("name");
      t.color = colorOf(r.n->attr("color"));
      t.parent = r.parent;
      if (r.ch) {
        const XmlNode& ch = *r.ch;
        if (const XmlNode* v = ch.child("Volume")) {
          t.vol = gainOf(v->num("value", 1), v->attr("unit"));
          knob(*v, {me, "vol", [u = v->attr("unit")](double x) { return gainOf(x, u); }, v});
        }
        if (const XmlNode* p = ch.child("Pan")) {
          const double lo = p->num("min", 0), hi = p->num("max", 1);
          t.pan = panOf(p->num("value", (lo + hi) / 2), p->attr("unit"), lo, hi);
          knob(*p, {me, "pan", [u = p->attr("unit"), lo, hi](double x) { return panOf(x, u, lo, hi); }, p});
        }
        if (const XmlNode* m = ch.child("Mute")) { t.mute = yes(m->attr("value")); knob(*m, {me, "mute", nullptr, m}); }
        t.solo = yes(ch.attr("solo"));
        if (auto o = byChannel.find(ch.attr("destination")); o != byChannel.end() && o->second != r.parent && o->second != me) t.out = o->second;
        t.sends.assign(returns.size(), 0);
        t.sendPre.assign(returns.size(), false);
        if (const XmlNode* L = ch.child("Sends"); L && r.kind != FTrack::Return)
          for (auto& sn : L->kids) {
            auto to = byChannel.find(sn.attr("destination"));
            const XmlNode* v = sn.child("Volume");
            if (sn.name != "Send" || !v || to == byChannel.end() || to->second < firstReturn) continue;
            const int k = to->second - firstReturn;
            const XmlNode* en = sn.child("Enable");
            const bool on = !en || en->attr("value").empty() || yes(en->attr("value"));
            t.sends[k] = on ? gainOf(v->num("value"), v->attr("unit")) : 0;
            t.sendPre[k] = sn.attr("type") == "pre";
            if (on) knob(*v, {me, "send:" + std::to_string(k), [u = v->attr("unit")](double x) { return gainOf(x, u); }, v});
          }
        if (const XmlNode* D = ch.child("Devices")) for (auto& d : D->kids) t.devices.push_back(device(d, me));
      }
      P.tracks.push_back(std::move(t));
    }
    if (!masterCh) return;
    if (const XmlNode* v = masterCh->child("Volume")) P.masterVol = gainOf(v->num("value", 1), v->attr("unit"));
    if (const XmlNode* D = masterCh->child("Devices")) for (auto& d : D->kids) P.masterDevices.push_back(device(d, -1));
  }
  void knob(const XmlNode& n, Param p) { if (const std::string id = n.attr("id"); !id.empty()) params[id] = std::move(p); }

  // ------------------------------------------------------------ clips
  std::vector<FPt> dots(const XmlNode& L, bool sec, double mul, double from = 0) const {  // mul: a second in beats, inside a clip
    std::vector<FPt> out;
    for (auto& q : L.kids) {
      if (q.name.size() < 5 || q.name.compare(q.name.size() - 5, 5, "Point") || q.name == "TimeSignaturePoint") continue;
      const std::string v = q.attr("value");
      const bool line = q.name == "RealPoint" && q.attr("interpolation", "linear") != "hold";
      const double t = q.num("time");
      out.push_back({(mul > 0 ? t * (sec ? mul : 1) : beats(t, sec)) - from, v == "true" ? 1.0 : v == "false" ? 0.0 : q.num("value"), !line});
    }
    std::stable_sort(out.begin(), out.end(), [](const FPt& a, const FPt& b) { return a.b < b.b; });
    return out;
  }
  // "64", "pb", "" = none this app has a lane for
  static std::string controller(const XmlNode& L) {
    const XmlNode* t = L.child("Target");
    const std::string e = t ? t->attr("expression") : "";
    if (e == "pitchBend") return "pb";
    if (e != "channelController" || t->attr("controller").empty()) return "";
    const int n = (int)t->num("controller", -1);
    return n >= 0 && n < 128 ? std::to_string(n) : "";
  }
  static void bendUnit(const XmlNode& L, const std::string& key, std::vector<FPt>& pts) {
    const std::string u = L.attr("unit");
    for (FPt& q : pts) q.v = std::clamp(key == "pb" && u == "semitones" ? 0.5 + q.v / 4 : u == "percent" ? q.v / 100 : q.v, 0.0, 1.0);
  }
  static std::string expression(const XmlNode& L) { const XmlNode* t = L.name == "Points" ? L.child("Target") : nullptr; return t ? t->attr("expression") : ""; }

  void addNotes(const XmlNode& L, bool sec, const Piece& p, FClip& c) {
    const bool own = in(L, sec);
    const double mul = own ? bps : 1;
    for (auto& n : L.kids) {
      if (n.name != "Note") continue;
      FNote q;
      q.s = n.num("time") * mul;
      q.l = std::max(1 / 64.0, n.num("duration", 0.25) * mul);
      q.p = std::clamp((int)n.num("key", 60), 0, 127);
      q.v = std::clamp(n.num("vel", 0.8), 0.0, 1.0);
      if (q.s + q.l <= p.off + 1e-6 || q.s >= p.off + p.len - 1e-6) continue;
      std::function<void(const XmlNode&, bool)> shape = [&](const XmlNode& x, bool s2) {
        for (auto& k : x.kids) {
          if (k.name == "Lanes") { shape(k, in(k, s2)); continue; }
          const std::string e = expression(k);
          if (e.empty()) continue;
          std::vector<FPt> pts = dots(k, in(k, s2), bps);
          std::vector<FPt>* to = e == "transpose" ? &q.slide : e == "pressure" || e == "polyPressure" ? &q.press : e == "timbre" ? &q.timbre : nullptr;
          if (e == "timbre" && bitwig && k.attr("unit") == "linear")
            for (FPt& d : pts) d.v = std::clamp(0.5 + d.v / 2, 0.0, 1.0);
          if (to && !pts.empty()) *to = std::move(pts); else if (!to) ++expr;
        }
      };
      shape(n, own);
      c.notes.push_back(std::move(q));
    }
  }

  std::string unpack(const XmlNode* f, std::string& name) {
    const std::string at = f ? f->attr("path") : "";
    name = U(fs::u8path(at).filename());
    if (at.empty() || !deep) return "";
    std::error_code ec;
    if (yes(f->attr("external"))) {
      for (const fs::path& p : {fs::u8path(at), fs::u8path(P.folder) / fs::u8path(at)}) if (p.is_absolute() && fs::is_regular_file(p, ec)) return U(p);
      return "";
    }
    if (auto have = unpacked.find(at); have != unpacked.end()) return have->second;
    std::string data, e2, to;
    if (zip && zip->get(at, (size_t)4 << 30, data, e2)) {
      std::string ext = lower(U(fs::u8path(at).extension()));
      if (ext.size() > 6 || ext.find_first_not_of(".abcdefghijklmnopqrstuvwxyz0123456789") != std::string::npos) ext.clear();
      to = U(fs::u8path(P.temp) / ("sound-" + std::to_string(unpacked.size()) + (ext.empty() ? ".wav" : ext)));
      std::ofstream o(fs::u8path(to), std::ios::binary);
      o.write(data.data(), (std::streamsize)data.size());
      o.close();
      if (!o) to.clear();
    }
    unpacked[at] = to;
    return to;
  }

  struct Look { std::string name; bool mute = false; double fi = 0, fo = 0, gain = 1, pitch = 0; };

  // what a clip holds (its own, or that of the timeline it refers to)
  std::vector<const XmlNode*> inside(const XmlNode& c) const {
    std::vector<const XmlNode*> r;
    for (auto& k : c.kids) if (isTimeline(k.name)) r.push_back(&k);
    if (r.empty())
      if (auto i = byId.find(c.attr("reference")); i != byId.end()) {
        if (isTimeline(i->second->name)) r.push_back(i->second);
        else for (auto& k : i->second->kids) if (isTimeline(k.name)) r.push_back(&k);
      }
    return r;
  }

  double lengthOf(const XmlNode& c, bool sec, int depth = 0) const {  // of its content, in beats: only asked when the clip names none
    double end = 0;
    if (depth > 8) return end;
    for (const XmlNode* k : inside(c)) {
      const bool s = in(*k, sec);
      if (k->name == "Audio" || k->name == "Video") end = std::max(end, k->num("duration") * bps);
      else if (k->name == "Warps") for (auto& w : k->kids) { if (w.name == "Warp") end = std::max(end, w.num("time") * (s ? bps : 1)); }
      else if (k->name == "Lanes") end = std::max(end, lengthOf(*k, s, depth + 1));
      else for (auto& n : k->kids) end = std::max(end, (n.num("time") + n.num("duration")) * (s ? bps : 1));
    }
    return end;
  }
  // the places a clip's content plays at: its loop goes round until it ends
  std::vector<Piece> pieces(const XmlNode& c, double start, double len, bool sec) const {
    const double k = sec ? bps : 1, off = c.num("playStart") * k, a = c.num("loopStart") * k, b = c.num("loopEnd") * k;
    if (len <= 0) len = c.attr("playStop").empty() ? lengthOf(c, sec) - off : c.num("playStop") * k - off;
    len = std::max(len > 0 ? 0.0 : 4.0, len);
    len = std::max(1 / 64.0, len);
    std::vector<Piece> r;
    if (c.attr("loopEnd").empty() || b - a < 1 / 32.0 || off >= b || off + len <= b + 1e-6) return {{start, len, off}};
    double at = 0, from = off;
    while (at < len - 1e-6 && r.size() < 4000) {
      const double l = std::min(b - from, len - at);
      r.push_back({start + at, l, from});
      at += l;
      from = a;
    }
    return r;
  }

  void put(int track, FClip c, const Piece& p, const Look& l, int scene, bool loop) {
    c.name = c.name.empty() ? l.name : c.name;
    c.mute = l.mute;
    c.start = p.start;
    c.len = p.len;
    c.off = p.off;
    c.scene = scene;
    if (scene >= 0) {
      c.start = 0;
      c.loop = loop;
      c.loopA = p.off;
      c.loopB = p.off + p.len;
      if (!seen.insert(std::to_string(track) + "/" + std::to_string(scene)).second) { ++slotsLost; return; }
    }
    P.tracks[track].clips.push_back(std::move(c));
  }

  void content(const XmlNode& c, int track, const Piece& p, Look l, bool sec, int scene, bool loop, int depth = 0) {
    if (depth > 12) return;
    const auto all = inside(c);
    FClip notes;
    bool any = false, shown = false;
    for (const XmlNode* k : all) {  // what lies over the whole clip: its own gain and transpose, its controllers
      const std::string e = expression(*k);
      if (e.empty()) continue;
      shown = true;
      std::vector<FPt> pts = dots(*k, in(*k, sec), bps);
      if (pts.empty()) continue;
      const bool flat = std::all_of(pts.begin(), pts.end(), [&](const FPt& q) { return std::fabs(q.v - pts[0].v) < 1e-6; });
      const std::string key = controller(*k);
      if (!key.empty()) { bendUnit(*k, key, pts); notes.ccs[key] = std::move(pts); }
      else if (e == "gain" || e == "transpose") { if (e == "gain") l.gain *= gainOf(pts[0].v, k->attr("unit")); else l.pitch += pts[0].v; if (!flat) ++lines; }
      else ++expr;
    }
    for (const XmlNode* k : all) {
      const bool s = in(*k, sec);
      if (k->name == "Notes") { addNotes(*k, sec, p, notes); any = shown = true; }
      else if (k->name == "Lanes") { content(*k, track, p, l, s, scene, loop, depth + 1); shown = true; }
      else if (k->name == "Clips") {  // clips inside the clip (Bitwig): each one, cut to what the outer one shows
        shown = true;
        std::vector<const XmlNode*> v;
        for (auto& q : k->kids) if (q.name == "Clip") v.push_back(&q);
        for (const XmlNode* q : v) {
          const bool cs = in(*q, s, "contentTimeUnit");
          for (const Piece& x : pieces(*q, q->num("time") * (s ? bps : 1), q->num("duration") * (s ? bps : 1), cs)) {
            const double a = std::max(x.start, p.off), b = std::min(x.start + x.len, p.off + p.len);
            if (b - a < 1e-4) continue;
            Look m = l;
            m.name = q->attr("name", l.name);
            m.mute = l.mute || q->attr("enable") == "false";
            if (v.size() > 1) m.fi = m.fo = 0;
            content(*q, track, {p.start + a - p.off, b - a, x.off + a - x.start}, m, cs, scene, loop, depth + 1);
          }
        }
      } else if (k->name == "Warps" || k->name == "Audio") {
        const XmlNode* au = k->name == "Audio" ? k : k->child("Audio");
        shown = true;
        if (!au) { ++(k->child("Video") ? video : other); continue; }
        audio(*k, *au, track, p, l, s, scene, loop);
      } else if (k->name == "Video") { ++video; shown = true; }
    }
    if (any || !notes.ccs.empty()) { notes.midi = true; put(track, std::move(notes), p, l, scene, loop); }
    else if (!shown) ++other;
  }

  void audio(const XmlNode& W, const XmlNode& au, int track, const Piece& p, const Look& l, bool sec, int scene, bool loop) {
    FClip c;
    c.midi = false;
    c.file = unpack(au.child("File"), c.fileName);
    c.name = l.name.empty() ? U(fs::u8path(c.fileName).stem()) : l.name;
    c.fi = l.fi;
    c.fo = l.fo;
    c.gain = l.gain;
    c.pitch = l.pitch;
    c.pitchOnly = true;
    Piece at = p;
    if (W.name == "Warps") {
      const bool cs = W.attr("contentTimeUnit") != "beats";
      for (auto& k : W.kids) if (k.name == "Warp") c.warp.push_back({k.num("contentTime") / (cs ? 1 : bps), k.num("time") * (sec ? bps : 1)});
      std::sort(c.warp.begin(), c.warp.end(), [](const FWarp& a, const FWarp& b) { return a.sec < b.sec; });
      // the song's own speed all the way: no stretching
      const double og = p.start - p.off, base = c.warp.empty() ? 0 : c.warp[0].beat - c.warp[0].sec * bps;
      bool plain = scene < 0 || !map.on();
      if (map.on()) {
        for (auto& w : c.warp) plain = plain && std::fabs(map.line(og + w.beat) - map.line(og) - w.sec * bps) < 0.002 * std::max(1.0, w.beat);
      } else for (auto& w : c.warp) plain = plain && std::fabs(w.beat - base - w.sec * bps) < 0.002 * std::max(1.0, std::fabs(w.beat));
      if (plain || c.warp.size() < 2) {
        c.warp.clear();
        at.off = plain && map.on() ? std::max(0.0, map.line(p.start) - map.line(og)) : p.off - base;  // it counts beats of the first tempo
      } else c.warped = true;
      const std::string how = lower(au.attr("algorithm"));
      c.warpMode = how.find("pitch") != std::string::npos ? "pitch" : how.find("slice") != std::string::npos ? "beats" : how.find("solo") != std::string::npos ? "ton" : "";
    }
    put(track, std::move(c), at, l, scene, loop);
  }

  void clip(const XmlNode& c, int track, bool sec) {
    const bool cs = in(c, sec, "contentTimeUnit");
    const double t = c.num("time"), a = beats(t, sec), len = c.attr("duration").empty() ? 0 : beats(t + c.num("duration"), sec) - a;
    const double k = in(c, sec, "fadeTimeUnit") ? map.bpmAt(a) / 60 : 1;
    const auto ps = pieces(c, a, len, cs);
    for (size_t i = 0; i < ps.size(); ++i) {
      Look l;
      l.name = c.attr("name");
      l.mute = c.attr("enable") == "false";
      l.fi = i ? 0 : std::max(0.0, c.num("fadeInTime") * k);
      l.fo = i + 1 < ps.size() ? 0 : std::max(0.0, c.num("fadeOutTime") * k);
      content(c, track, ps[i], l, cs, -1, false);
    }
  }

  // ------------------------------------------------------------ the arrangement
  struct Later { int track; std::string key; std::vector<FPt> pts; };
  std::vector<Later> later;  // controllers of a whole track: into its clips, once they are all there
  int trackOf(const std::string& id, int around) const { auto i = byTrack.find(id); return id.empty() ? around : i == byTrack.end() ? -2 : i->second; }

  void lanes(const XmlNode& n, int track, bool sec) {
    track = trackOf(n.attr("track"), track);
    sec = in(n, sec);
    if (n.name == "Arrangement" || n.name == "Lanes") { for (auto& k : n.kids) if (k.name == "Lanes" || k.name == "Clips" || k.name == "Points" || k.name == "Notes") lanes(k, track, sec); return; }
    if (n.name == "Points") return points(n, track, sec);
    if (track < 0) return;
    if (n.name == "Clips") { for (auto& c : n.kids) if (c.name == "Clip") clip(c, track, sec); return; }
    // notes right on the track: one clip as long as they are
    FClip c;
    double end = 0;
    for (auto& q : n.kids) if (q.name == "Note") end = std::max(end, beats(q.num("time") + q.num("duration"), sec));
    if (end <= 0) return;
    const Piece p{0, std::ceil(end / 4) * 4, 0};
    addNotes(n, sec, p, c);
    Look l;
    l.name = P.tracks[track].name;
    put(track, std::move(c), p, l, -1, false);
  }

  void points(const XmlNode& n, int track, bool sec) {
    const XmlNode* tg = n.child("Target");
    if (!tg) return;
    std::vector<FPt> pts = dots(n, sec, 0);
    for (FPt& q : pts) q.b = std::max(0.0, q.b);
    if (pts.empty()) return;
    if (const std::string id = tg->attr("parameter"); !id.empty()) {
      auto k = params.find(id);
      if (k == params.end()) { if (id != tempoId) ++otherAuto; return; }
      const Param& q = k->second;
      FAuto a{q.target, std::move(pts), q.conv};
      if (const std::string u = n.attr("unit"); q.node && !u.empty() && u != q.node->attr("unit")) {  // the line counts in a unit of its own
        const double lo = q.node->num("min", 0), hi = q.node->num("max", 1);
        if (q.target == "pan") a.conv = [u, lo, hi](double v) { return panOf(v, u, lo, hi); };
        else if (q.target != "mute") a.conv = [u](double v) { return gainOf(v, u); };
      }
      (q.track < 0 ? P.masterAutos : P.tracks[q.track].autos).push_back(std::move(a));
      return;
    }
    const std::string key = controller(n);
    if (key.empty() || track < 0) { ++expr; return; }
    bendUnit(n, key, pts);
    later.push_back({track, key, std::move(pts)});
  }

  void intoClips() {
    for (Later& L : later) {
      bool any = false;
      for (FClip& c : P.tracks[L.track].clips) {
        if (!c.midi || c.scene >= 0) continue;
        std::vector<FPt> in;
        const FPt* was = nullptr;
        for (FPt& q : L.pts) {
          if (q.b <= c.start + 1e-9) { was = &q; continue; }
          if (q.b < c.start + c.len) in.push_back({q.b - c.start + c.off, q.v, q.hold});
        }
        if (was) in.insert(in.begin(), {c.off, was->v, was->hold});
        if (!in.empty()) { c.ccs[L.key] = std::move(in); any = true; }
      }
      if (!any) ++expr;
    }
  }

  // ------------------------------------------------------------ the clip launcher
  void slots(const XmlNode& n, int track, bool sec, int scene) {
    track = trackOf(n.attr("track"), track);
    sec = in(n, sec);
    if (n.name == "ClipSlot") {
      const XmlNode* c = n.child("Clip");
      if (!c || track < 0) return;
      const bool cs = in(*c, sec, "contentTimeUnit");
      const double k = cs ? bps : 1, a = c->num("loopStart") * k, b = c->num("loopEnd") * k;
      const bool loop = !c->attr("loopEnd").empty() && b - a > 1 / 32.0;
      Piece p = loop ? Piece{0, b - a, a} : pieces(*c, 0, c->num("duration") * (sec ? bps : 1), cs)[0];
      Look l;
      l.name = c->attr("name");
      l.mute = c->attr("enable") == "false";
      content(*c, track, p, l, cs, scene, loop);
      return;
    }
    for (auto& k : n.kids) if (k.name == "Lanes" || k.name == "ClipSlot") slots(k, track, sec, scene);
  }

  void read() {
    index(*root);
    transport();
    structure();
    if (const XmlNode* ar = root->child("Arrangement")) lanes(*ar, -2, false);
    intoClips();
    for (FTrack& t : P.tracks)  // the file did not say what it holds
      if (t.kind == FTrack::Audio && std::any_of(t.clips.begin(), t.clips.end(), [](const FClip& c) { return c.midi; })) t.kind = FTrack::Midi;
    if (const XmlNode* S = root->child("Scenes"))
      for (auto& s : S->kids) {
        if (s.name != "Scene") continue;
        P.scenes.push_back({s.attr("name"), 0, colorOf(s.attr("color"))});
        slots(s, -2, false, (int)P.scenes.size() - 1);
      }
    if (video) P.notes.push_back(many(video, "video clip", "video clips"));
    if (other) P.notes.push_back(many(other, "clip", "clips") + " of a kind Fortuan does not have");
    if (slotsLost) P.notes.push_back(many(slotsLost, "part", "parts") + " of launcher clips");
    if (otherAuto) P.notes.push_back("automation of " + many(otherAuto, "unknown knob", "unknown knobs"));
    if (vcas) P.notes.push_back(many(vcas, "VCA fader", "VCA faders"));
    if (expr) P.notes.push_back(many(expr, "expression line", "expression lines") + " of notes or clips");
    if (lines) P.notes.push_back("moves of clip gain or pitch: " + many(lines, "clip keeps", "clips keep") + " its first value");
  }
};

uint64_t le64(const char* p) { return fm::zip::rd64(p); }
}  // namespace

std::string vstPreset(const std::string& id, const std::string& sound, const std::string& window) {
  std::string s = "VST3";
  fm::zip::wr32(s, 1);
  s += (id + std::string(32, '0')).substr(0, 32);
  fm::zip::wr64(s, 48 + sound.size() + window.size());
  s += sound + window + "List";
  fm::zip::wr32(s, window.empty() ? 1 : 2);
  s += "Comp";
  fm::zip::wr64(s, 48);
  fm::zip::wr64(s, sound.size());
  if (window.empty()) return s;
  s += "Cont";
  fm::zip::wr64(s, 48 + sound.size());
  fm::zip::wr64(s, window.size());
  return s;
}

bool readVstPreset(const std::string& f, std::string& id, std::string& sound, std::string& window) {
  if (f.size() < 56 || f.compare(0, 4, "VST3")) return false;
  id = f.substr(8, 32);
  const uint64_t at = le64(f.data() + 40);
  if (at > f.size() - 8 || f.compare((size_t)at, 4, "List")) return false;
  const uint32_t n = std::min<uint32_t>(fm::zip::rd32(f.data() + at + 4), 64);
  for (uint32_t i = 0; i < n; ++i) {
    const uint64_t e = at + 8 + i * 20ull;
    if (e + 20 > f.size()) break;
    const uint64_t from = le64(f.data() + e + 4), size = le64(f.data() + e + 12);
    if (from > f.size() || size > f.size() - from) continue;
    if (!f.compare((size_t)e, 4, "Comp")) sound = f.substr((size_t)from, (size_t)size);
    if (!f.compare((size_t)e, 4, "Cont")) window = f.substr((size_t)from, (size_t)size);
  }
  return !sound.empty() || !window.empty();
}

bool isDawproject(const std::string& path) {
  static const std::string end = ".dawproject";
  return path.size() > end.size() && lower(path.substr(path.size() - end.size())) == end;
}

bool readDawproject(const std::string& path, Project& out, std::string& err, bool deep) {
  out = Project();
  const fs::path file = fs::u8path(path);
  std::string bytes, xml;
  fm::zip::Reader z;
  if (deep || !xmlOnly(path, xml)) {
    std::ifstream in(file, std::ios::binary);
    if (!in) { err = "cannot be read"; return false; }
    bytes.assign(std::istreambuf_iterator<char>(in), {});
    if (!z.open(bytes, err, true) || !z.get("project.xml", (size_t)256 << 20, xml, err)) return false;
  }
  XmlNode root;
  if (!rest::parseXml(xml, root, err)) { err = "is damaged (project.xml: " + err + ")"; return false; }
  if (root.name != "Project") { err = "is not a DAWproject"; return false; }
  const XmlNode* app = root.child("Application");
  out.app = app ? app->attr("name") + (app->attr("version").empty() ? "" : " " + app->attr("version")) : "";
  if (out.app.rfind("Fortuan", 0) == 0) out.sameLevel = false;  // our own song: its Master already leaves the room above
  if (out.app.rfind("Bitwig", 0) == 0) { out.panLaw = 1; out.panK = 1.6396; out.panMid = 1.00016; }  // as bitwig_read.cpp
  out.name = U(file.stem());
  out.file = path;
  out.folder = U(fs::absolute(file).parent_path());
  out.sections = out.launcher = true;
  if (deep) {
    std::error_code ec;
    out.temp = U(fs::temp_directory_path() / ("fortuan-daw-" + fm::edits::newId()));
    fs::create_directories(fs::u8path(out.temp), ec);
  }
  Reader r{out, deep};
  r.zip = deep ? &z : nullptr;
  r.root = &root;
  r.bitwig = out.app.rfind("Bitwig", 0) == 0;
  r.read();
  return true;
}

}  // namespace fn::imports
