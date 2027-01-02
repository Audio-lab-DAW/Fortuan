// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a .bwproject (see bitwig_read.h).
#include "imports/bitwig_read.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <set>
#include <unordered_map>

#include "imports/common.h"
#include "imports/daw_read.h"
#include "imports/plug_state.h"
#include "zip.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {
std::string U(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }

// ------------------------------------------------------------ the tree
struct Obj;
struct Val {
  uint8_t t = 0x0a;
  double n = 0;                                     // numbers and yes / no
  std::string s;                                    // text, bytes, an id, a colour
  Obj* o = nullptr;                                 // an object, or the one a reference points at (after resolve())
  uint32_t ref = 0;
  std::vector<Val> list;                            // objects
};
struct Obj {
  uint32_t cls = 0;
  std::vector<std::pair<uint32_t, Val>> f;
  const Val* at(uint32_t k) const { for (auto& q : f) if (q.first == k) return &q.second; return nullptr; }
  double num(uint32_t k, double d = 0) const { const Val* v = at(k); return v && v->t >= 1 && v->t <= 7 ? v->n : d; }
  bool yes(uint32_t k, bool d = false) const { return num(k, d ? 1 : 0) != 0; }
  std::string str(uint32_t k) const { const Val* v = at(k); return v && v->t == 8 ? v->s : ""; }
  const Obj* obj(uint32_t k) const { const Val* v = at(k); return v ? v->o : nullptr; }
  const std::vector<Val>& objs(uint32_t k) const { static const std::vector<Val> none; const Val* v = at(k); return v ? v->list : none; }
};

struct Tree {
  const std::string& d;
  size_t p;
  bool bad = false;
  int depth = 0;
  std::deque<Obj> all;                              // in the order the file names them: a reference is a place in it, from 1
  std::vector<Val*> refs;

  Tree(const std::string& bytes, size_t at) : d(bytes), p(at) {}
  size_t things = 0;                                // values and objects read: each takes far more memory than its bytes
  static constexpr size_t kMostThings = 20000000;
  bool need(uint64_t n) { if (bad || n > d.size() - p) bad = true; return !bad; }
  uint64_t be(int n) { if (!need((size_t)n)) return 0; uint64_t v = 0; for (int i = 0; i < n; ++i) v = v << 8 | (uint8_t)d[p++]; return v; }
  std::string text() {
    const uint32_t n = (uint32_t)be(4);
    std::string o;
    if (!(n & 0x80000000u)) { if (need(n)) { o = d.substr(p, n); p += n; } return o; }
    const size_t m = (size_t)(n & 0x7fffffffu);
    if (!need((uint64_t)m * 2)) return o;
    for (size_t i = 0; i < m; ++i) {
      uint32_t c = (uint32_t)be(2);
      if (c >= 0xD800 && c < 0xDC00 && i + 1 < m) { c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)be(2) - 0xDC00); ++i; }
      if (c < 0x80) o += (char)c;
      else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
      else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
      else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    }
    return o;
  }
  void object(uint32_t cls, Val& v) {
    v.t = 9;
    if (++things > kMostThings) { bad = true; return; }
    if (cls == 1) { v.t = 0x0b; v.ref = (uint32_t)be(4); return; }
    if (++depth > 400 || all.size() > 20000000) { bad = true; --depth; return; }
    all.push_back({cls, {}});
    Obj& o = all.back();
    v.o = &o;
    while (!bad) {
      const uint32_t k = (uint32_t)be(4);
      if (!k || bad) break;
      o.f.emplace_back(k, Val());
      value(o.f.back().second);
    }
    --depth;
  }
  void value(Val& v) {
    v.t = (uint8_t)be(1);
    if (++things > kMostThings) { bad = true; return; }
    auto sign = [&](int n) { const uint64_t x = be(n); return n == 1 ? (double)(int8_t)x : n == 2 ? (double)(int16_t)x : n == 4 ? (double)(int32_t)x : (double)(int64_t)x; };
    switch (v.t) {
      case 0x01: v.n = sign(1); break;
      case 0x02: v.n = sign(2); break;
      case 0x03: v.n = sign(4); break;
      case 0x04: v.n = sign(8); break;
      case 0x05: v.n = be(1) ? 1 : 0; break;
      case 0x06: { const uint32_t x = (uint32_t)be(4); float f; std::memcpy(&f, &x, 4); v.n = f; break; }
      case 0x07: { const uint64_t x = be(8); std::memcpy(&v.n, &x, 8); break; }
      case 0x08: v.s = text(); break;
      case 0x09: object((uint32_t)be(4), v); break;
      case 0x0a: break;
      case 0x0b: v.ref = (uint32_t)be(4); break;
      case 0x0d: { const uint32_t n = (uint32_t)be(4); if (need(n)) { v.s = d.substr(p, n); p += n; } break; }
      case 0x0f: { const uint32_t n = (uint32_t)be(4); if (need((uint64_t)n * 4)) p += (size_t)n * 4; break; }
      case 0x12:
        while (!bad) {
          const uint32_t c = (uint32_t)be(4);
          if (c == 3 || bad) break;
          Val x;
          object(c, x);
          v.list.push_back(std::move(x));
        }
        break;
      case 0x14:
        while (!bad && be(1)) {
          Val x;
          x.s = text();
          std::string key = std::move(x.s);
          object((uint32_t)be(4), x);
          x.s = std::move(key);
          v.list.push_back(std::move(x));
        }
        break;
      case 0x15: case 0x16: if (need(16)) { v.s = d.substr(p, 16); p += 16; } break;
      case 0x17: { const uint32_t n = (uint32_t)be(4); if (need((uint64_t)n * 4)) p += (size_t)n * 4; break; }
      case 0x19: { const uint32_t n = (uint32_t)be(4); for (uint32_t i = 0; i < n && !bad; ++i) text(); break; }
      case 0x1a: object((uint32_t)be(4), v); text(); break;
      default: bad = true;
    }
    if ((v.t == 0x06 || v.t == 0x07) && !std::isfinite(v.n)) { v.t = 0x0a; v.n = 0; }  // no number: the usual value then
  }
  // references become the objects they mean
  void resolve(Val& v) {
    if (v.ref >= 1 && v.ref <= all.size()) v.o = &all[v.ref - 1];
    for (Val& x : v.list) resolve(x);
  }
  void resolve() { for (Obj& o : all) for (auto& q : o.f) resolve(q.second); }
};

uint32_t colorOf(const Obj& o, uint32_t key) {
  const Val* v = o.at(key);
  if (!v || v->t != 0x16 || v->s.size() != 16) return 0;
  uint32_t c = 0xff;
  for (int i = 0; i < 3; ++i) {
    uint32_t x = 0;
    for (int k = 0; k < 4; ++k) x = x << 8 | (uint8_t)v->s[(size_t)(i * 4 + k)];
    float f;
    std::memcpy(&f, &x, 4);
    c = c << 8 | (uint32_t)std::lround(std::clamp(std::isfinite(f) ? f : 0.f, 0.f, 1.f) * 255);
  }
  return c;
}
double cube(double v) { return v <= 0 ? 0 : v * v * v; }  // a level's dial is the cube root of its gain

struct Reader {
  Project& P;
  bool deep;
  fm::zip::Reader* zip = nullptr;
  std::unordered_map<const Obj*, int> trackOf;                       // -1 = the Master
  std::unordered_map<const Obj*, std::pair<const FDevice*, int>> dummy;
  struct Param { int track; std::string target; std::function<double(double)> conv; };
  std::unordered_map<const Obj*, Param> params;                      // a mixer dial
  std::unordered_map<const Obj*, std::string> devId;                 // a device of a track's own chain
  std::vector<const Obj*> trackObj;
  const Obj* master = nullptr;
  const Obj* tempoDial = nullptr;
  size_t modulators = 0, lost = 0, expr = 0;
  std::unordered_map<std::string, std::string> found;

  // ------------------------------------------------------------ devices
  static const Obj* inner(const Obj& d) { const Obj* q = d.obj(407); return q ? q : &d; }
  std::string soundOf(const Obj* file, std::string& name) {          // <1193>, a recording
    if (!file) return "";
    const Obj* w = file->obj(4766);
    name = w ? w->str(1298) : "";
    if (name.empty()) name = file->str(4767);
    name = bareName(name);                                           // looked for beside the project by this name
    if (!deep) return "";
    std::vector<fs::path> look;
    const std::string rel = w ? w->str(3386) : "";
    if (!rel.empty()) look.push_back(fs::u8path(P.folder) / fs::u8path(rel));
    std::string abs;
    if (const Obj* a = w ? w->obj(3387) : nullptr) abs = a->str(59);
    if (!abs.empty()) look.push_back(fs::u8path(abs));
    if (const Obj* a = w ? w->obj(21) : nullptr) for (const Val& x : a->objs(3163)) if (x.o) look.push_back(fs::u8path(x.o->str(59)));
    std::error_code ec;
    for (const fs::path& p : look) if (!p.empty() && p.is_absolute() && fs::is_regular_file(p, ec)) return U(p);
    // by its name, in the folders Bitwig keeps beside the project
    if (auto i = found.find(name); i != found.end()) return i->second;
    std::string hit;
    for (const char* sub : {"samples", "bounce", "recordings", "."}) {
      const fs::path p = fs::u8path(P.folder) / sub / fs::u8path(name);
      if (hit.empty() && !name.empty() && fs::is_regular_file(p, ec)) hit = U(p);
    }
    return found[name] = hit;
  }
  void contents(const Obj& c, FDevice& d, int depth) {               // <211>: a device's dials by their names
    for (const Val& x : c.objs(524)) {
      if (!x.o) continue;
      const Obj& q = *x.o;
      const std::string k = q.str(697);
      if (q.at(310)) d.num[k] = q.num(310);
      else if (q.at(303)) d.num[k] = q.num(303);
      else if (q.at(627)) d.num[k] = q.num(627);
      if (const Obj* chain = q.obj(2273)) {                          // a place for devices inside it
        FChain ch;
        ch.name = k;
        ch.mute = !chain->yes(4993, true);
        if (const Obj* in = chain->obj(841)) if (depth < 12) for (const Val& y : in->objs(135)) if (y.o) ch.devices.push_back(device(*y.o, depth + 1));
        if (!ch.devices.empty()) d.chains.push_back(std::move(ch));
      }
      if (const Obj* multi = q.obj(1868))                            // a Sampler's sounds
        for (const Val& z : multi->objs(1901)) {
          const Obj* s = z.o ? z.o->obj(1902) : nullptr;
          const Obj* file = s ? s->obj(1864) : nullptr;
          if (!file) continue;
          FSample w;
          w.file = soundOf(file, w.fileName);
          w.rate = file->num(148, 48000);
          w.frames = std::round(file->num(149) * w.rate);
          w.keyLo = (int)z.o->num(1903, 0);
          w.keyHi = (int)z.o->num(1904, 127);
          w.velLo = (int)z.o->num(1905, 1);
          w.velHi = (int)z.o->num(1906, 127);
          w.root = (int)s->num(1884, 60);
          w.start = std::round(s->num(1886) * w.rate);
          w.end = std::round(s->num(1887) * w.rate);
          d.samples.push_back(std::move(w));
        }
    }
  }
  FDevice device(const Obj& outer, int depth) {
    const Obj& n = *inner(outer);
    FDevice d;
    const std::string own = n.str(5465), was = n.str(154);
    d.name = !own.empty() ? own : was;
    d.on = n.yes(163);
    d.instrument = n.num(157) == 2;
    d.noteEffect = n.num(157) == 1;
    const std::string file = n.str(3045), ext = lower(U(fs::u8path(file).extension())), clap = n.str(11977);
    d.plugFormat = !clap.empty() ? "clap" : ext == ".vstpreset" ? "vst3" : ext == ".fxb" || ext == ".fxp" ? "vst2" : ext == ".aupreset" ? "au" : "";
    if (const Obj* m = n.obj(6389)) modulators += m->objs(6726).size();
    if (!d.plugFormat.empty()) {
      d.kind = "bitwig:plugin";
      d.name = was.empty() ? d.name : was;
      d.plugId = !clap.empty() ? clap : n.str(3300);
      if (deep && zip) {
        std::string data, e;
        if (zip->get("plugin-states/" + file, (size_t)512 << 20, data, e)) readPlugState(data, d);
      }
    } else {
      d.kind = "bitwig:" + was;
      if (const Obj* c = n.obj(164)) contents(*c, d, depth);
    }
    for (uint32_t post : {5370u}) if (const Obj* fx = n.obj(post)) if (const Obj* chain = fx->obj(2273)) if (const Obj* in = chain->obj(841)) {
      FChain ch;
      ch.name = "POST_FX";
      if (depth < 12) for (const Val& y : in->objs(135)) if (y.o) ch.devices.push_back(device(*y.o, depth + 1));
      if (!ch.devices.empty()) d.chains.push_back(std::move(ch));
    }
    return d;
  }

  // ------------------------------------------------------------ tracks
  struct Tr { const Obj* n; int parent; FTrack::Kind kind; };
  void structure(const Obj& root) {
    std::vector<Tr> order;
    std::function<void(const Obj&, int, int)> walk = [&](const Obj& group, int parent, int depth) {
      for (const Val& x : group.objs(1246)) {
        if (!x.o || depth > 60) continue;
        const Obj& q = *x.o;
        if (q.at(1246) || q.at(1248)) {                              // a group: its own track carries the mixer
          const Obj* own = q.obj(1248);
          const int me = (int)order.size();
          order.push_back({own ? own : &q, parent, FTrack::Group});
          walk(q, me, depth + 1);
        } else order.push_back({&q, parent, q.num(2343) == 1 ? FTrack::Audio : FTrack::Midi});
      }
    };
    const Obj* top = root.obj(1245);
    if (!top) return;
    walk(*top, -1, 0);
    master = top->obj(1248);
    const int firstReturn = (int)order.size();
    for (const Val& x : top->objs(1247)) if (x.o) order.push_back({x.o, -1, FTrack::Return});
    for (size_t i = 0; i < order.size(); ++i) trackOf[order[i].n] = (int)i;
    if (master) trackOf[master] = -1;
    for (size_t i = 0; i < order.size(); ++i) {
      const Obj& n = *order[i].n;
      const int me = (int)i;
      FTrack t;
      t.kind = order[i].kind;
      t.id = "bw" + std::to_string(i);
      t.name = n.str(347);
      t.color = colorOf(n, 1356);
      t.parent = order[i].parent;
      if (const Obj* m = n.obj(357)) {
        if (const Obj* v = m->obj(420)) { t.vol = cube(v->num(712, 1)); params[v] = {me, "vol", cube}; }
        if (const Obj* v = m->obj(421)) { t.pan = v->num(712); params[v] = {me, "pan", nullptr}; }
        if (const Obj* v = m->obj(422)) { t.mute = v->yes(210); params[v] = {me, "mute", nullptr}; }
        t.solo = m->yes(424);
        t.sends.assign(order.size() - (size_t)firstReturn, 0);
        t.sendPre.assign(t.sends.size(), false);
        if (t.kind != FTrack::Return)
          for (const Val& s : m->objs(165)) {
            if (!s.o) continue;
            const Obj* v = s.o->obj(2739);
            auto to = trackOf.find(s.o->obj(3024));
            if (!v || to == trackOf.end() || to->second < firstReturn) continue;
            const int k = to->second - firstReturn;
            t.sends[(size_t)k] = cube(v->num(712));
            params[v] = {me, "send:" + std::to_string(k), cube};
          }
      }
      if (!n.yes(4992, true)) t.mute = true;                         // a track that is switched off
      devicesOf(n, t.devices, me);
      if (t.kind == FTrack::Audio && std::any_of(t.devices.begin(), t.devices.end(), [](const FDevice& d) { return d.instrument && d.on; })) t.kind = FTrack::Midi;
      P.tracks.push_back(std::move(t));
      trackObj.push_back(&n);
    }
    if (!master) return;
    if (const Obj* m = master->obj(357)) if (const Obj* v = m->obj(420)) P.masterVol = cube(v->num(712, 1));
    devicesOf(*master, P.masterDevices, -1);
  }
  void devicesOf(const Obj& track, std::vector<FDevice>& out, int me) {
    const Obj* chain = track.obj(356);
    if (!chain) return;
    int i = 0;
    for (const Val& x : chain->objs(324)) {
      if (!x.o) continue;
      devId[x.o] = "d" + std::to_string(me) + "." + std::to_string(i++);
      out.push_back(device(*x.o, 0));
    }
  }

  // ------------------------------------------------------------ automation
  // a dot's handle c (-1 .. 1) bends the line to the next one: an exponential, its strength measured from Bitwig's exports
  static double bent(double c, double x) {
    const double k = 3.72 * c + 2.08 * c * c * c;
    return std::fabs(k) < 1e-3 ? x : (1 - std::exp(-k * x)) / (1 - std::exp(-k));
  }
  static std::vector<FPt> dots(const Obj* lane) {
    struct Dot { double b, v, c; bool hold; };
    std::vector<Dot> q;
    if (lane) for (const Val& x : lane->objs(543)) if (x.o) q.push_back({x.o->num(687), x.o->num(655), x.o->num(2982), x.o->num(13726) == 0});
    std::stable_sort(q.begin(), q.end(), [](const Dot& a, const Dot& b) { return a.b < b.b; });
    std::vector<FPt> r;
    for (size_t i = 0; i < q.size(); ++i) {
      r.push_back({q[i].b, q[i].v, q[i].hold});
      if (q[i].hold || i + 1 == q.size() || std::fabs(q[i].c) < 1e-3 || q[i + 1].b - q[i].b < 1 / 32.0) continue;
      const int n = (int)std::clamp((q[i + 1].b - q[i].b) * 8, 4.0, 24.0);
      for (int k = 1; k < n; ++k) { const double x = (double)k / n; r.push_back({q[i].b + x * (q[i + 1].b - q[i].b), q[i].v + bent(q[i].c, x) * (q[i + 1].v - q[i].v), false}); }
    }
    return r;
  }
  static double valueAt(const std::vector<FPt>& p, double b) {
    if (p.empty()) return 0;
    if (b <= p.front().b) return p.front().v;
    for (size_t i = 1; i < p.size(); ++i)
      if (b < p[i].b) { const FPt &a = p[i - 1], &q = p[i]; return a.hold ? a.v : a.v + (q.v - a.v) * (b - a.b) / std::max(1e-9, q.b - a.b); }
    return p.back().v;
  }
  // the dots of p between a and b, moved so that a lies on `to`
  static void cut(const std::vector<FPt>& p, double a, double b, double to, std::vector<FPt>& out) {
    if (p.empty() || b - a < 1e-6) return;
    bool hold = false;
    for (auto& q : p) if (q.b <= a + 1e-9) hold = q.hold;
    out.push_back({to, valueAt(p, a), hold});
    for (auto& q : p) if (q.b > a + 1e-9 && q.b < b - 1e-9) out.push_back({q.b - a + to, q.v, q.hold});
    out.push_back({b - a + to, valueAt(p, b - 1e-7), true});
  }
  // the lane as it is heard: the dots of the song, and over them the automation clips
  std::vector<FPt> lane(const Obj& L) {
    const Obj* w = L.obj(11660);
    if (!w) return {};
    const std::vector<FPt> base = dots(w->obj(13740));
    struct Clip { double at, len, off, a, b; bool loop; std::vector<FPt> p; };
    std::vector<Clip> clips;
    for (const Val& x : w->objs(543)) {
      if (!x.o) continue;
      const Obj* body = x.o->obj(10985);
      const Obj* in = body ? body->obj(4329) : nullptr;
      Clip c{x.o->num(687), x.o->num(38), 0, 0, 0, false, dots(in ? in->obj(1166) : nullptr)};
      if (const Obj* l = x.o->obj(10971)) {
        c.loop = l->yes(2449);
        if (const Obj* q = l->obj(2450)) { c.a = q->num(687); c.b = c.a + q->num(38); }
        if (const Obj* q = l->obj(2444)) c.off = q->num(687);
      }
      if (!c.p.empty() && c.len > 1e-6) clips.push_back(std::move(c));
    }
    if (clips.empty()) return base;
    std::stable_sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.at < b.at; });
    std::vector<FPt> out;
    double at = 0;
    for (size_t i = 0; i < clips.size(); ++i) {
      const Clip& c = clips[i];
      if (c.at > at + 1e-6) {
        if (!base.empty()) cut(base, at, c.at, at, out);
        else if (out.empty()) out.push_back({at, c.p.front().v, true});
      }
      double t = std::max(at, c.at), off = c.off + (t - c.at);
      const double end = c.at + c.len;
      for (int round = 0; t < end - 1e-6 && round < 4000; ++round) {
        const bool goes = c.loop && c.b - c.a > 1 / 64.0 && off < c.b;
        const double n = goes ? std::min(end - t, c.b - off) : end - t;
        cut(c.p, off, off + n, t, out);
        t += n;
        off = c.a;
        if (!goes) break;
      }
      at = std::max(at, end);
    }
    if (!base.empty()) cut(base, at, std::max(at + 1, base.back().b + 1), at, out);
    return out;
  }
  void automation() {
    auto of = [&](const Obj& n, int me) {
      std::vector<const Obj*> lanes;
      auto add = [&](const Obj* L) { if (L && std::find(lanes.begin(), lanes.end(), L) == lanes.end()) lanes.push_back(L); };
      if (const Obj* w = n.obj(11721)) for (uint32_t k : {1210u, 16259u}) for (const Val& x : w->objs(k)) add(x.o);
      if (const Val* views = n.at(360)) for (const Val& x : views->list) if (x.o) add(x.o->obj(1254));
      std::set<std::string> have;
      for (const Obj* L : lanes) {
        const Obj* to = L->obj(675);
        if (!to) continue;
        std::vector<FPt> p = lane(*L);
        if (p.empty()) continue;
        FAuto a;
        int track = me;
        if (const Obj* dial = to->obj(65)) {
          if (dial == tempoDial) { tempo(p); continue; }
          auto i = params.find(dial);
          if (i == params.end()) { ++lost; continue; }
          track = i->second.track;
          a.target = i->second.target;
          a.conv = i->second.conv;
          if (a.target == "mute") { ++lost; continue; }
        } else if (const Obj* d = to->obj(236)) {
          auto i = devId.find(d);
          if (i == devId.end()) { ++lost; continue; }                // a device inside another one
          const std::string path = to->str(237), pid = "PID", last = path.substr(path.rfind('/') + 1);
          std::string key = path;
          if (last.rfind(pid, 0) == 0) key = "p" + std::to_string((uint32_t)std::strtoul(last.c_str() + 3, nullptr, 16));
          else if (path.rfind("CONTENTS/", 0) == 0) key = path.substr(9);
          a.target = i->second + "/" + key;
          std::vector<FDevice>& L2 = me < 0 ? P.masterDevices : P.tracks[(size_t)me].devices;
          const size_t at = (size_t)std::atoi(i->second.c_str() + i->second.find('.') + 1);
          if (i->second.compare(0, i->second.find('.'), "d" + std::to_string(me)) || at >= L2.size()) { ++lost; continue; }
          L2[at].knob[a.target] = key;
        } else continue;
        a.pts = std::move(p);
        const std::string once = std::to_string(track) + "/" + a.target;
        if (!have.insert(once).second) continue;
        (track < 0 ? P.masterAutos : P.tracks[(size_t)track].autos).push_back(std::move(a));
      }
    };
    for (size_t i = 0; i < trackObj.size(); ++i) of(*trackObj[i], (int)i);
    if (master) of(*master, -1);
  }
  void tempo(const std::vector<FPt>& p) {                            // 0 .. 1 is 20 .. 666 beats a minute
    auto bpm = [](double v) { return std::clamp(20 + v * 646, 20.0, 666.0); };
    P.tempo.clear();
    P.bpm = bpm(p.front().v);
    P.tempoRamp0 = false;
    for (auto& q : p) {
      if (q.b <= 1e-6) { P.bpm = bpm(q.v); P.tempoRamp0 = !q.hold; continue; }
      P.tempo.push_back({q.b, bpm(q.v), !q.hold});
    }
  }

  // ------------------------------------------------------------ clips
  void clip(const Obj& c, FTrack& t, int scene) {
    FClip k;
    k.scene = scene;
    k.start = scene >= 0 ? 0 : c.num(687);
    k.len = c.num(38);
    k.mute = c.yes(4344);
    k.fi = c.num(6471);
    k.fo = c.num(6472);
    k.fiS = k.foS = al::FadeS(true);
    if (k.len <= 0) return;
    const Obj* body = c.obj(10985);
    const Obj* look = body ? body->obj(4329) : nullptr;
    if (look) { k.name = look->str(11556); k.color = colorOf(*look, 11559); }
    if (const Obj* l = c.obj(10971)) {
      k.loop = l->yes(2449);
      if (const Obj* q = l->obj(2450)) { k.loopA = q->num(687); k.loopB = k.loopA + q->num(38); }
      if (const Obj* q = l->obj(2444)) k.off = q->num(687);
    }
    if (!(k.loopB > k.loopA)) k.loop = false;
    const Obj* lanes = look ? look->obj(1180) : nullptr;
    if (!lanes) return;
    if (c.cls != 238) {
      if (deep)
        for (const Val& key : lanes->objs(6347)) {
          if (!key.o) continue;
          for (const Val& x : key.o->objs(543)) {
            if (!x.o) continue;
            FNote n;
            n.p = std::clamp((int)key.o->num(238, 60), 0, 127);
            n.s = x.o->num(687);
            n.l = std::max(1 / 64.0, x.o->num(38, 0.25));
            n.v = std::clamp(x.o->num(239, 0.8), 0.0, 1.0);
            n.mute = x.o->yes(4344);
            n.chance = std::clamp(x.o->num(11772, 1), 0.0, 1.0);
            if (const Obj* e = x.o->obj(648)) expr += e->f.size() > 1 && !e->objs(543).empty();
            k.notes.push_back(n);
          }
        }
      std::stable_sort(k.notes.begin(), k.notes.end(), [](const FNote& a, const FNote& b) { return a.s < b.s; });
      t.clips.push_back(std::move(k));
      return;
    }
    // recordings: a clip can hold several, one after the other
    k.midi = false;
    struct Ev { const Obj* o; double at, len; };
    std::vector<Ev> ev;
    for (const Val& line : lanes->objs(6347)) if (line.o) for (const Val& x : line.o->objs(543)) if (x.o) ev.push_back({x.o, x.o->num(687), x.o->num(38)});
    std::vector<FClip> made;
    for (const Ev& e : ev) {
      const Obj* w = e.o->obj(648);
      const Obj* src = w ? w->obj(525) : nullptr;
      const Obj* file = src ? src->obj(1204) : nullptr;
      if (!file) continue;
      FClip q = k;
      q.file = soundOf(file, q.fileName);
      if (q.name.empty()) q.name = U(fs::u8path(q.fileName).stem());
      const double off = e.o->num(3076);
      if (const Obj* m = w->obj(402)) for (const Val& x : m->objs(543)) if (x.o) q.warp.push_back({x.o->num(166), x.o->num(687) - off + e.at});
      std::stable_sort(q.warp.begin(), q.warp.end(), [](const FWarp& a, const FWarp& b) { return a.beat < b.beat; });
      q.warped = q.warp.size() >= 2;
      const int mode = (int)w->num(1200, 1);
      q.warpMode = mode == 3 ? "cx" : "";
      const double efi = e.o->num(4697), efo = e.o->num(4698);       // the recording's own fades, inside the clip
      if (k.loop && scene < 0) {
        double at = k.start, from = k.firstLoopOffset();
        // A Bitwig loop repeats at song beats even when the audio plays at its own speed.
        if ((q.warped || P.tempo.empty()) && ev.size() == 1 && efi <= 0 && efo <= 0 && e.at <= std::min(k.loopA, from) &&
            e.at + e.len >= k.loopB) {
          made.push_back(std::move(q));
          continue;
        }
        const double end = k.start + k.len;
        for (int r = 0; at < end - 1e-6 && r < 1024; ++r) {
          const double n = std::min(end - at, k.loopB - from);
          const double x = std::max(e.at, from), y = std::min(e.at + e.len, from + n);
          if (y - x > 1e-6) {
            FClip z = q;
            z.loop = false;
            z.start = at + x - from;
            z.len = y - x;
            z.off = x;
            const double fi = z.start <= k.start + 1e-6 ? k.fi : 0;
            const double fo = z.start + z.len >= end - 1e-6 ? k.fo : 0;
            z.fi = std::clamp(std::max(fi, x <= e.at + 1e-6 ? efi : 0), 0.0, z.len);
            z.fo = std::clamp(std::max(fo, y >= e.at + e.len - 1e-6 ? efo : 0), 0.0, z.len);
            made.push_back(std::move(z));
          }
          at += n;
          from = k.loopA;
        }
        continue;
      }
      // the stretch of the clip this one fills
      const double whole = k.loop ? k.loopB - k.loopA : k.len;
      const double a = std::max(e.at, k.loop ? k.loopA : k.off), b = std::min(e.at + e.len, k.loop ? k.loopB : k.off + k.len);
      if (b - a < 1e-6) continue;
      const bool head = std::fabs(a - e.at) < 1e-6, tail = std::fabs(b - e.at - e.len) < 1e-6;
      if (std::fabs(b - a - whole) < 0.01 && ev.size() == 1) { if (head) q.fi = std::max(q.fi, efi); if (tail) q.fo = std::max(q.fo, efo); made.push_back(std::move(q)); continue; }
      if (k.loop) { made.push_back(std::move(q)); continue; }
      q.start = k.start + a - k.off;
      q.len = b - a;
      q.off = a;
      if (a > k.off + 1e-6) q.fi = 0;
      if (b < k.off + k.len - 1e-6) q.fo = 0;
      if (head) q.fi = std::max(q.fi, efi);
      if (tail) q.fo = std::max(q.fo, efo);
      made.push_back(std::move(q));
    }
    if (scene >= 0 && made.size() > 1) { ++lost; made.resize(1); }
    for (FClip& q : made) t.clips.push_back(std::move(q));
  }
  void clips() {
    for (size_t i = 0; i < trackObj.size(); ++i) {
      FTrack& t = P.tracks[i];
      if (t.kind != FTrack::Midi && t.kind != FTrack::Audio) continue;
      const Obj* w = trackObj[i]->obj(11256);
      if (!w) continue;
      if (const Obj* line = w->obj(11662)) for (const Val& x : line->objs(543)) if (x.o) clip(*x.o, t, -1);
      if (const Obj* line = w->obj(11663)) {
        int row = 0;
        for (const Val& x : line->objs(561)) { if (x.o) if (const Obj* c = x.o->obj(576)) clip(*c, t, row); ++row; }
      }
    }
  }

  void transport(const Obj& project) {
    tempoDial = project.obj(529);
    if (tempoDial) P.bpm = std::clamp(tempoDial->num(712, 120), 20.0, 666.0);
    P.tempoRamp0 = false;
    if (const Obj* m = project.obj(10972))
      for (const Val& x : m->objs(543)) if (x.o) P.markers.push_back({x.o->num(687), x.o->str(2443), colorOf(*x.o, 3666)});
    std::stable_sort(P.markers.begin(), P.markers.end(), [](const FMarker& a, const FMarker& b) { return a.b < b.b; });
    if (const Obj* s = project.obj(530)) if (const Obj* v = s->obj(702)) {
      const double n = v->num(704, 4), d = v->num(705, 4);
      if (n >= 1 && n <= 64 && d >= 1 && d <= 64) { P.sigN = (int)n; P.sigD = (int)d; }
    }
  }
};
}  // namespace

bool isBitwigProject(const std::string& path) { return lower(U(fs::u8path(path).extension())) == ".bwproject"; }

bool readBitwig(const std::string& path, Project& out, std::string& err, bool deep) {
  out = Project();
  const fs::path file = fs::u8path(path);
  std::string d;
  if (!readProject(path, d, err)) return false;
  auto hex = [&](size_t at) { size_t v = 0; for (size_t i = at; i < at + 8; ++i) { const char c = d[i]; if (!std::isxdigit((unsigned char)c)) return (size_t)0; v = v * 16 + (size_t)(std::isdigit((unsigned char)c) ? c - '0' : (c | 32) - 'a' + 10); } return v; };
  if (d.size() < 50 || d.compare(0, 4, "BtWg")) { err = "is not a Bitwig Studio project"; return false; }
  const size_t start = hex(16);
  if (start < 42 || start >= d.size()) { err = "is damaged"; return false; }
  Tree t(d, start);
  Val top;
  t.object((uint32_t)t.be(4), top);
  if (t.bad || !top.o) { err = "is damaged, or of a newer Bitwig Studio"; return false; }
  t.resolve();
  const Obj& root = *top.o;
  const Obj* project = root.obj(400);
  if (!project) { err = "holds no project"; return false; }
  fm::zip::Reader z;
  std::string e2;
  const std::string_view rest = std::string_view(d).substr(t.p);
  const size_t zipAt = rest.find("PK\x03\x04");
  const bool haveZip = deep && zipAt != std::string_view::npos && z.open(rest.substr(zipAt), e2, true);
  out.app = "Bitwig Studio";
  if (const size_t at = d.find("application_version_name"); at != std::string::npos && at < start) {
    const size_t p = at + std::strlen("application_version_name");
    if (p + 5 <= start && d[p] == 8) {
      const size_t n = (size_t)(uint8_t)d[p + 1] << 24 | (size_t)(uint8_t)d[p + 2] << 16 | (size_t)(uint8_t)d[p + 3] << 8 | (size_t)(uint8_t)d[p + 4];
      if (n < 40 && p + 5 + n <= start) out.app += " " + d.substr(p + 5, n);
    }
  }
  out.name = U(file.stem());
  out.file = path;
  out.folder = U(fs::absolute(file).parent_path());
  out.sections = out.launcher = true;
  out.panLaw = 1;
  out.panK = 1.6396;
  out.panMid = 1.00016;
  Reader r{out, deep};
  r.zip = haveZip ? &z : nullptr;
  r.transport(*project);
  r.structure(root);
  if (deep) r.automation();
  r.clips();
  if (r.modulators) out.notes.push_back("Bitwig's modulators (" + std::to_string(r.modulators) + ")");
  if (r.lost) out.notes.push_back("automation of " + std::to_string(r.lost) + (r.lost == 1 ? " dial" : " dials") + " inside a device or without a place here");
  if (r.expr) out.notes.push_back("note expressions of " + std::to_string(r.expr) + (r.expr == 1 ? " note" : " notes"));
  return true;
}

}  // namespace fn::imports
