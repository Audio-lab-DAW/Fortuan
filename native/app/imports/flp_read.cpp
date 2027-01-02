// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads an FL Studio project. The file is a header and a row of events: a number that says what it is, then
// 1, 2 or 4 bytes, or a length and that many. What the numbers mean follows the public work of PyFLP (GPL-3) and DawVert
// (GPL-3); no code of theirs is here.
//
// FL Studio keeps sounds in channels, not in tracks: the playlist holds patterns (notes for any channel) and sound clips.
// Here every channel that plays becomes a track, a mixer insert that several channels go to becomes a group around them.
#include "imports/flp_read.h"

#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

#include "imports/common.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {

uint32_t le(const std::string& s, size_t at, int n) {
  uint32_t v = 0;
  for (int i = 0; i < n && at + i < s.size(); ++i) v |= (uint32_t)(uint8_t)s[at + i] << (8 * i);
  return v;
}
void put8(std::string& o, uint32_t c) {
  if (c < 0x80) o += (char)c;
  else if (c < 0x800) { o += (char)(0xc0 | c >> 6); o += (char)(0x80 | (c & 63)); }
  else if (c < 0x10000) { o += (char)(0xe0 | c >> 12); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
  else { o += (char)(0xf0 | c >> 18); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
}
uint32_t colorOf(uint32_t v) { return 0xff000000u | (v & 0xff) << 16 | (v & 0xff00) | (v >> 16 & 0xff); }  // the file: red first

struct Plug { std::string internal, name, data; uint32_t color = 0; };
struct Channel {
  int iid = 0, type = 0, insert = 0;
  Plug plug;
  std::string sample;
  bool on = true;
  double vol = 10000, pan = 6400, pitch = 0;
  int root = 60;
};
struct Note { uint32_t pos = 0, len = 0; int flags = 0, channel = 0, key = 60, pan = 64, vel = 100; };
struct Pattern { std::string name; uint32_t color = 0, len = 0; std::vector<Note> notes; };
struct Item { uint32_t pos = 0, len = 0; int base = 20480, index = 0, track = 0, flags = 0; uint32_t from = 0, to = 0; };
struct Track { std::string name; uint32_t color = 0; bool on = true; };
struct Arrangement { std::string name; std::string playlist; std::vector<Item> items; std::map<int, Track> tracks; };
struct Slot { Plug plug; bool on = true; };
struct Insert { std::string name; uint32_t color = 0; std::vector<Slot> slots; double vol = 12800, pan = 0; };
struct Marker { uint32_t pos = 0; int type = 0; std::string name; };

double faderGain(double v) { return v <= 0 ? 0 : std::pow(v / 12800.0, 2.89); }  // 80 % = -5.6 dB, 125 % = +5.6 dB
double channelGain(double v) { return v <= 0 ? 0 : std::pow(v / 12800.0, 1.5); }

// what a wrapped plug-in's event holds: VST2 or VST3, its number, its name
void wrapped(const std::string& d, FDevice& out) {
  uint32_t code = 0;
  std::string guid, name;
  for (size_t at = 4; at + 12 <= d.size();) {
    const uint32_t id = le(d, at, 4);
    const uint64_t n = le(d, at + 4, 4);
    if (le(d, at + 8, 4) != 0 || n > d.size() - at - 12) break;
    const std::string v = d.substr(at + 12, (size_t)n);
    if (id == 51) code = le(v, 0, 4);
    else if (id == 52) guid = v;
    else if (id == 54) name = v.c_str();
    at += 12 + (size_t)n;
  }
  if (!name.empty()) out.name = name;
  if (guid.size() == 16 && code == 0) {
    out.plugFormat = "vst3";
    static const char* h = "0123456789ABCDEF";
    for (unsigned char c : guid) { out.plugId += h[c >> 4]; out.plugId += h[c & 15]; }
  } else {
    out.plugFormat = "vst2";
    out.plugId = std::to_string(code);
  }
  out.text["state"] = "unread";  // FL keeps a plug-in's settings in a wrapping of its own
}

FDevice device(const Plug& p, bool on, bool instrument) {
  FDevice d;
  d.on = on;
  d.instrument = instrument;
  d.name = !p.name.empty() ? p.name : p.internal;
  if (lowered(p.internal) == "fruity wrapper") {
    d.kind = "daw:plugin";
    wrapped(p.data, d);
  } else d.kind = "flstudio:" + p.internal;
  return d;
}

struct Reader {
  Project& P;
  bool deep;
  double ppq = 96;
  bool wide = false;    // text in two bytes a letter (FL 11.5 on)
  int version = 20;
  std::map<int, Channel> channels;
  std::map<int, Pattern> patterns;
  std::map<int, Arrangement> arrs;
  std::vector<Insert> inserts;
  std::vector<Marker> markers;
  int current = 0, masterPitch = 0;
  size_t automation = 0, slides = 0;

  std::string text(const std::string& v) const {
    std::string o;
    if (!wide) { o = v.c_str(); return o; }
    for (size_t i = 0; i + 1 < v.size(); i += 2) {
      uint32_t c = le(v, i, 2);
      if (!c) break;
      if (c >= 0xd800 && c < 0xdc00 && i + 3 < v.size()) { c = 0x10000 + ((c - 0xd800) << 10) + (le(v, i + 2, 2) - 0xdc00); i += 2; }
      put8(o, c);
    }
    return o;
  }

  void parse(const std::string& d, size_t at) {
    Channel* ch = nullptr;
    Pattern* pat = nullptr;
    Arrangement* arr = nullptr;
    Insert ins;
    Plug slot;
    bool slotOn = true, inMixer = false;
    int curTempo = 0, track = -1;
    double fine = 0;
    while (at < d.size()) {
      const int id = (uint8_t)d[at++];
      uint32_t v = 0;
      std::string s;
      if (id < 64) { v = le(d, at, 1); at += 1; }
      else if (id < 128) { v = le(d, at, 2); at += 2; }
      else if (id < 192) { v = le(d, at, 4); at += 4; }
      else {
        uint64_t n = 0;
        for (int shift = 0; at < d.size() && shift < 42; shift += 7) {
          const uint8_t b = (uint8_t)d[at++];
          n |= (uint64_t)(b & 127) << shift;
          if (b < 128) break;
        }
        if (n > d.size() - at) break;
        s = d.substr(at, (size_t)n);
        at += (size_t)n;
      }
      switch (id) {
        case 199: {  // the version of FL Studio, always one byte a letter
          const std::string ver = s.c_str();
          P.app = "FL Studio " + ver.substr(0, ver.find('.', ver.find('.') + 1));
          version = std::atoi(ver.c_str());
          const size_t dot = ver.find('.');
          wide = version > 11 || (version == 11 && dot != std::string::npos && std::atoi(ver.c_str() + dot + 1) >= 5);
          break;
        }
        case 156: if (v >= 10000 && v <= 999000) P.bpm = v / 1000.0; break;
        case 66: curTempo = (int)v; if (curTempo >= 10 && curTempo <= 999) P.bpm = curTempo + fine; break;
        case 93: fine = v / 1000.0; if (curTempo) P.bpm = curTempo + fine; break;
        case 17: if (v >= 1 && v <= 64) P.sigN = (int)v; break;
        case 18: if (v == 2 || v == 4 || v == 8 || v == 16) P.sigD = (int)v; break;
        // channels
        case 64: ch = &channels[(int)v]; ch->iid = (int)v; inMixer = false; break;
        case 21: if (ch) ch->type = (int)v; break;
        case 0: if (ch) ch->on = v != 0; break;
        case 22: if (ch) ch->insert = (int8_t)v; break;
        case 196: if (ch) ch->sample = text(s); break;
        case 135: if (ch && v < 128) ch->root = (int)v; break;
        case 219:
          if (ch && s.size() >= 12) { ch->pan = (int32_t)le(s, 0, 4); ch->vol = le(s, 4, 4); ch->pitch = (int32_t)le(s, 8, 4); }
          break;
        case 201: (inMixer ? slot : ch ? ch->plug : slot).internal = text(s); break;
        case 203: (inMixer ? slot : ch ? ch->plug : slot).name = text(s); break;
        case 213: (inMixer ? slot : ch ? ch->plug : slot).data = s; break;
        case 128: (inMixer ? slot : ch ? ch->plug : slot).color = colorOf(v); break;
        // patterns
        case 65: pat = &patterns[(int)v]; break;
        case 193: if (pat) pat->name = text(s); break;
        case 150: if (pat) pat->color = colorOf(v); break;
        case 164: if (pat) pat->len = v; break;
        case 224:
          if (pat) for (size_t i = 0; i + 24 <= s.size() && pat->notes.size() < 200000; i += 24) {
            Note n;
            n.pos = le(s, i, 4);
            n.flags = (int)le(s, i + 4, 2);
            n.channel = (int)le(s, i + 6, 2);
            n.len = le(s, i + 8, 4);
            n.key = (int)le(s, i + 12, 2);
            n.vel = (uint8_t)s[i + 21];
            pat->notes.push_back(n);
          }
          break;
        // markers (of the first arrangement)
        case 148: if (arrs.size() <= 1) markers.push_back({v & 0xffffff, (int)(v >> 24), ""}); break;
        case 205: if (arrs.size() <= 1 && !markers.empty()) markers.back().name = text(s); break;
        // arrangements
        case 99: arr = &arrs[(int)v]; track = -1; break;
        case 100: current = (int)v; break;
        case 241: if (arr) arr->name = text(s); break;
        case 233: if (arr) arr->playlist = s; break;
        case 238: if (arr && s.size() >= 13) { track = (int)le(s, 0, 4) - 1; Track& t = arr->tracks[track]; t.color = colorOf(le(s, 4, 4)); t.on = s[12] != 0; } break;
        case 239: if (arr && track >= 0) arr->tracks[track].name = text(s); break;
        // the mixer: an insert is everything up to its output
        case 236: inMixer = true; ch = nullptr; slot = Plug(); slotOn = true; break;
        case 204: ins.name = text(s); inMixer = true; break;
        case 149: ins.color = colorOf(v); break;
        case 98:
          if (!slot.internal.empty()) {
            if (ins.slots.size() < v + 1 && v < 16) ins.slots.resize(v + 1);
            if (v < ins.slots.size()) ins.slots[v] = {slot, slotOn};
          }
          slot = Plug();
          break;
        case 147: inserts.push_back(ins); ins = Insert(); slot = Plug(); break;
        case 225:  // the mixer's numbers, 12 bytes each
          for (size_t i = 0; i + 12 <= s.size(); i += 12) {
            const int what = (uint8_t)s[i + 4], where = (int)le(s, i + 6, 2), n = (where >> 6) & 127, sl = where & 63;
            const int32_t val = (int32_t)le(s, i + 8, 4);
            if (n >= (int)inserts.size()) continue;
            if (what == 192) inserts[n].vol = val;
            else if (what == 193) inserts[n].pan = val;
            else if (what == 0 && sl < (int)inserts[n].slots.size()) inserts[n].slots[sl].on = val != 0;
          }
          break;
        default: break;
      }
    }
  }

  double beats(double ticks) const { return ticks / ppq; }

  void playlists(Arrangement& a) {
    // an item is 32 bytes, from FL 21 on 60
    const size_t size = version >= 21 && a.playlist.size() % 60 == 0 ? 60 : a.playlist.size() % 32 == 0 ? 32 : 60;
    for (size_t i = 0; i + size <= a.playlist.size() && a.items.size() < 100000; i += size) {
      const std::string& s = a.playlist;
      Item it;
      it.pos = le(s, i, 4);
      it.base = (int)le(s, i + 4, 2);
      it.index = (int)le(s, i + 6, 2);
      it.len = le(s, i + 8, 4);
      it.track = (version >= 13 || (version == 12 && a.tracks.size() > 199) ? 499 : 198) - (int)le(s, i + 12, 2);
      it.flags = (int)le(s, i + 18, 2);
      it.from = le(s, i + 24, 4);
      it.to = le(s, i + 28, 4);
      a.items.push_back(it);
    }
  }

  FNote note(const Note& n) const {
    FNote o;
    o.s = beats(n.pos);
    o.l = beats(n.len ? n.len : ppq / 4);  // the step sequencer writes no length
    o.p = std::clamp(n.key, 0, 127);
    o.v = std::clamp(n.vel / 128.0, 0.0, 1.0);
    return o;
  }

  void run() {
    for (auto& [id, a] : arrs) playlists(a);
    Arrangement* a = nullptr;
    if (auto i = arrs.find(current); i != arrs.end()) a = &i->second;
    else if (!arrs.empty()) a = &arrs.begin()->second;
    const bool arranged = a && !a->items.empty();
    if (arrs.size() > 1) P.notes.push_back(arrs.size() == 2 ? "the second arrangement" : "the other " + std::to_string(arrs.size() - 1) + " arrangements");

    std::map<int, std::vector<FClip>> clips;  // a channel's clips
    auto muted = [&](const Item& it) { auto t = a->tracks.find(it.track); return (it.flags & 0x1000) != 0 || (t != a->tracks.end() && !t->second.on); };
    auto notesOf = [&](const Pattern& p, int iid) {
      FClip c;
      c.name = p.name;
      c.color = p.color;
      for (const Note& n : p.notes) if (n.channel == iid) { c.notes.push_back(note(n)); if (n.flags & 8) ++slides; }
      return c;
    };
    auto longOf = [&](const Pattern& p) {
      double end = p.len;
      if (end <= 0) for (const Note& n : p.notes) end = std::max(end, (double)n.pos + (n.len ? n.len : ppq / 4));
      const double bar = P.sigN * 4.0 / P.sigD;
      return std::max(bar, std::ceil(beats(end) / bar - 1e-6) * bar);
    };
    if (arranged) {
      for (const Item& it : a->items) {
        const double start = beats(it.pos), len = beats(it.len);
        if (len <= 0) continue;
        if (it.index > it.base) {  // a pattern
          auto p = patterns.find(it.index - it.base);
          if (p == patterns.end()) continue;
          for (auto& [iid, ch] : channels) {
            FClip c = notesOf(p->second, iid);
            if (c.notes.empty()) continue;
            c.start = start;
            c.len = len;
            c.off = it.from != 0xffffffffu && it.from != 0xbf800000u ? beats(it.from) : 0;
            c.mute = muted(it);
            clips[iid].push_back(std::move(c));
          }
        } else {
          auto i = channels.find(it.index);
          if (i == channels.end()) continue;
          if (i->second.type == 5) { ++automation; continue; }
          FClip c;
          c.midi = false;
          c.start = start;
          c.len = len;
          float from = 0;  // where in the sound it starts, in milliseconds
          std::memcpy(&from, &it.from, 4);
          if (std::isfinite(from) && from > 0) c.off = from / 1000.0 * P.bpm / 60;
          c.mute = muted(it);
          c.file = deep ? resolve(i->second.sample, c.fileName) : "";
          if (!deep) c.fileName = i->second.sample;
          if (c.fileName.empty()) continue;
          c.name = !i->second.plug.name.empty() ? i->second.plug.name : c.fileName;
          c.pitch = i->second.pitch / 100;
          clips[it.index].push_back(std::move(c));
        }
      }
    } else {  // no playlist: each pattern is a scene
      int row = 0;
      for (auto& [id, p] : patterns) {
        bool any = false;
        for (auto& [iid, ch] : channels) {
          FClip c = notesOf(p, iid);
          if (c.notes.empty()) continue;
          c.scene = row;
          c.len = longOf(p);
          c.loop = true;
          c.loopB = c.len;
          clips[iid].push_back(std::move(c));
          any = true;
        }
        if (any) { P.scenes.push_back({p.name.empty() ? "Pattern " + std::to_string(id) : p.name, 0, p.color}); ++row; }
      }
    }

    // ---- the channels and their mixer inserts
    std::map<int, int> users;
    for (auto& [iid, ch] : channels) if (clips.count(iid) && ch.insert > 0) ++users[ch.insert];
    auto effects = [&](const Insert& in, std::vector<FDevice>& out) {
      for (const Slot& s : in.slots) if (!s.plug.internal.empty()) out.push_back(device(s.plug, s.on, false));
    };
    std::map<int, int> group;  // insert -> the index of its group
    for (auto& [iid, ch] : channels) {
      auto mine = clips.find(iid);
      if (mine == clips.end()) continue;
      const Insert* in = ch.insert > 0 && ch.insert < (int)inserts.size() ? &inserts[ch.insert] : nullptr;
      const bool shared = in && users[ch.insert] > 1;
      if (shared && !group.count(ch.insert)) {
        FTrack g;
        g.kind = FTrack::Group;
        g.id = "flins" + std::to_string(ch.insert);
        g.name = !in->name.empty() ? in->name : "Insert " + std::to_string(ch.insert);
        g.color = in->color;
        g.vol = faderGain(in->vol);
        g.pan = std::clamp(in->pan / 6400, -1.0, 1.0);
        effects(*in, g.devices);
        group[ch.insert] = (int)P.tracks.size();
        P.tracks.push_back(std::move(g));
      }
      FTrack t;
      t.id = "flch" + std::to_string(iid);
      bool notes = false, sound = false;
      for (auto& c : mine->second) (c.midi ? notes : sound) = true;
      t.kind = notes ? FTrack::Midi : FTrack::Audio;
      t.name = !ch.plug.name.empty() ? ch.plug.name : in && !in->name.empty() ? in->name : !ch.plug.internal.empty() ? ch.plug.internal : "Channel " + std::to_string(iid + 1);
      t.color = ch.plug.color;
      t.mute = !ch.on;
      t.vol = channelGain(ch.vol);
      t.pan = std::clamp((ch.pan - 6400) / 6400, -1.0, 1.0);
      if (notes) {
        if (!ch.plug.internal.empty()) t.devices.push_back(device(ch.plug, true, true));
        else if (!ch.sample.empty()) {
          FDevice d;
          d.kind = "flstudio:Sampler";
          d.name = "Sampler";
          d.instrument = true;
          FSample sm;
          sm.file = deep ? resolve(ch.sample, sm.fileName) : "";
          if (!deep) sm.fileName = ch.sample;
          sm.root = ch.root;
          d.samples.push_back(sm);
          d.num["Globals/PlaybackMode"] = 1;
          d.num["VolumeAndPan/Volume"] = -12;
          t.devices.push_back(d);
        }
      }
      if (shared) t.parent = group[ch.insert];
      else if (in) {  // its own insert: the insert's level, pan and effects are the track's
        t.vol *= faderGain(in->vol);
        t.pan = std::clamp(t.pan + in->pan / 6400, -1.0, 1.0);
        effects(*in, t.devices);
      }
      // a channel with both notes and sound clips: the clips go to a track of their own
      FTrack extra;
      if (notes && sound) {
        extra = t;
        extra.kind = FTrack::Audio;
        extra.id += "a";
        extra.devices.clear();
        for (auto& c : mine->second) if (!c.midi) extra.clips.push_back(c);
      }
      for (auto& c : mine->second) if (c.midi == notes) t.clips.push_back(std::move(c));
      P.tracks.push_back(std::move(t));
      if (notes && sound) P.tracks.push_back(std::move(extra));
    }
    if (!inserts.empty()) {
      P.masterVol = std::clamp(faderGain(inserts[0].vol), 0.0, 4.0);
      effects(inserts[0], P.masterDevices);
    }
    for (const Marker& m : markers) if (m.type == 0) P.markers.push_back({beats(m.pos), m.name, 0});
    std::stable_sort(P.markers.begin(), P.markers.end(), [](const FMarker& x, const FMarker& y) { return x.b < y.b; });
    if (automation) P.notes.push_back(std::to_string(automation) + (automation == 1 ? " automation clip" : " automation clips"));
    if (slides) P.notes.push_back("slide notes play as notes");
    P.notes.push_back("sends between mixer inserts: check levels");
  }

  // FL writes "%FLStudioFactoryData%/..." for its own sounds
  std::string resolve(std::string file, std::string& name) const {
    std::replace(file.begin(), file.end(), '\\', '/');
    if (!file.empty() && file[0] == '%') {
      const size_t e = file.find('%', 1);
      const std::string key = file.substr(1, e == std::string::npos ? 0 : e - 1), rest = e == std::string::npos ? "" : file.substr(e + 1);
      std::vector<std::string> roots;
      const char* home = std::getenv("HOME");
      if (key == "FLStudioFactoryData") roots = {"/Applications/FL Studio 2024.app/Contents/Resources/FL", "/Applications/FL Studio 2025.app/Contents/Resources/FL",
                                                 "/Applications/FL Studio.app/Contents/Resources/FL", "C:/Program Files/Image-Line/FL Studio 2024", "C:/Program Files/Image-Line/FL Studio 2025"};
      else if (home) roots = {std::string(home) + "/Documents/Image-Line/FL Studio"};
      // what follows the %folder% stays inside it: one that climbs out is looked for by its name in the project only
      if (("/" + rest + "/").find("/../") != std::string::npos) return findSound(P.folder, bareName(file), name);
      std::error_code ec;
      for (auto& r : roots) if (fs::is_regular_file(fs::u8path(r + rest), ec)) { file = r + rest; break; }
    }
    return findSound(P.folder, file, name);
  }
};
}  // namespace

bool isFlStudioProject(const std::string& path) { return endsIn(path, ".flp"); }

bool readFlStudio(const std::string& path, Project& out, std::string& err, bool deep) {
  out = Project();
  std::string d;
  if (!readBytes(path, d)) { err = "cannot be read"; return false; }
  if (d.size() < 22 || d.compare(0, 4, "FLhd") != 0 || d.compare(14, 4, "FLdt") != 0) { err = "is not an FL Studio project"; return false; }
  const uint32_t ppq = le(d, 12, 2);
  if (ppq < 1) { err = "is damaged"; return false; }
  const fs::path file = fs::u8path(path);
  out.app = "FL Studio";
  out.name = utf8(file.stem());
  out.file = path;
  out.folder = utf8(fs::absolute(file).parent_path());
  Reader r{out, deep};
  r.ppq = ppq;
  r.parse(d, 22);
  r.run();
  if (out.tracks.empty()) { err = "has nothing that plays"; return false; }
  return true;
}

}  // namespace fn::imports
