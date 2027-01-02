// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a Studio One (Fender Studio Pro) song. It is a ZIP: the tracks in Song/song.xml, what their clips
// point at in Song/mediapool.xml, notes in Performances/*.musicx (binary JSON), the mixer in Devices/*.xml. Positions are
// in beats, a tempo is seconds a beat. What is where follows studio-one-mcp and Music-Organiser (MIT); no code of theirs is here.
#include "imports/s1_read.h"

#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

#include "imports/common.h"
#include "rest/dawproject.h"  // the XML reader
#include "zip.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {
using rest::XmlNode;

// ---- binary JSON
struct Val {
  double n = 0;
  std::string s;
  std::map<std::string, Val> o;
  std::vector<Val> a;
  const Val* get(const char* k) const { auto i = o.find(k); return i == o.end() ? nullptr : &i->second; }
  double num(const char* k, double def = 0) const { const Val* v = get(k); return v && std::isfinite(v->n) ? v->n : def; }
  std::string str(const char* k) const { const Val* v = get(k); return v ? v->s : std::string(); }
};
struct Ubj {
  const std::string& d;
  size_t at = 0;
  bool bad = false;
  bool full = false;  // more entries than any part holds: each takes far more memory than its byte
  size_t entries = 0;
  uint64_t big(int n) { uint64_t v = 0; if (at + n > d.size()) { bad = true; at = d.size(); return 0; } for (int i = 0; i < n; ++i) v = v << 8 | (uint8_t)d[at++]; return v; }
  bool number(char t, double& out) {
    switch (t) {
      case 'i': out = (int8_t)big(1); return true;
      case 'U': out = (double)big(1); return true;
      case 'I': out = (int16_t)big(2); return true;
      case 'l': out = (int32_t)big(4); return true;
      case 'L': out = (double)(int64_t)big(8); return true;
      case 'd': { const uint32_t u = (uint32_t)big(4); float f; std::memcpy(&f, &u, 4); out = f; return true; }
      case 'D': { const uint64_t u = big(8); double f; std::memcpy(&f, &u, 8); out = f; return true; }
      default: return false;
    }
  }
  std::string text() {
    double n = -1;
    if (at >= d.size() || !number(d[at++], n) || !(n >= 0 && n <= (double)(d.size() - at))) { bad = true; at = d.size(); return ""; }
    std::string s = d.substr(at, (size_t)n);
    at += (size_t)n;
    return s;
  }
  Val value(int depth = 0) {
    Val v;
    if (depth > 64 || at >= d.size()) { bad = true; return v; }
    if (++entries > 4000000) { bad = full = true; at = d.size(); return v; }
    const char t = d[at++];
    if (t == '{') { while (!bad && at < d.size() && d[at] != '}') { std::string k = text(); v.o[k] = value(depth + 1); } ++at; }
    else if (t == '[') { while (!bad && at < d.size() && d[at] != ']') v.a.push_back(value(depth + 1)); ++at; }
    else if (t == 'S') v.s = text();
    else if (t == 'T') v.n = 1;
    else if (t == 'F' || t == 'Z') v.n = 0;
    else if (!number(t, v.n)) bad = true;
    return v;
  }
};

const XmlNode* xid(const XmlNode& n, const char* id) {  // a child by its x:id
  for (auto& k : n.kids) if (k.attr("x:id") == id) return &k;
  return nullptr;
}
const XmlNode* deepFind(const XmlNode& n, const char* name) {
  if (n.name == name) return &n;
  for (auto& k : n.kids) if (const XmlNode* f = deepFind(k, name)) return f;
  return nullptr;
}
template <class F> void walk(const XmlNode& n, F&& f) { f(n); for (auto& k : n.kids) walk(k, f); }
uint32_t colorOf(const std::string& s) {  // "AARRGGBB"
  return s.size() == 8 ? 0xff000000u | ((uint32_t)std::strtoul(s.c_str() + 2, nullptr, 16) & 0xffffff) : 0;
}

struct Clip { std::string file, data; double seconds = 0; };

struct Reader {
  Project& P;
  bool deep;
  fm::zip::Reader zip;
  double spb = 0.5;  // seconds a beat
  std::map<std::string, Clip> media;
  std::map<std::string, const XmlNode*> channels;  // uniqueID -> a channel of the mixer or of the instrument tracks
  std::map<std::string, const XmlNode*> synths;    // an instrument's id -> where the file keeps it
  std::map<std::string, int> byChannel;            // mixer channel id -> our track
  std::map<std::string, std::string> kindOf;       // mixer channel id -> its group ("AudioGroup", ...)
  std::vector<std::unique_ptr<XmlNode>> docs;
  size_t envelopes = 0, patterns = 0, takes = 0, fades = 0, tooBig = 0, damaged = 0;

  const XmlNode* xml(const std::string& name) {
    std::string t, e, err;
    if (!zip.get(name, 64u << 20, t, e)) return nullptr;
    if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) t.erase(0, 3);  // Studio One starts its XML with a byte mark
    auto n = std::make_unique<XmlNode>();
    if (!rest::parseXml(t, *n, err)) return nullptr;
    docs.push_back(std::move(n));
    return docs.back().get();
  }

  static std::string pathOf(std::string url) {
    if (url.rfind("file://", 0) == 0) url = url.substr(7);
    if (url.size() > 2 && url[0] == '/' && url[2] == ':') url = url.substr(1);  // Windows: /C:/...
    return url;
  }

  void pool() {
    const XmlNode* m = xml("Song/mediapool.xml");
    if (!m) return;
    walk(*m, [&](const XmlNode& n) {
      const std::string id = n.attr("mediaID");
      if (id.empty()) return;
      Clip c;
      for (auto& k : n.kids) {
        if (k.attr("x:id") == "path") c.file = pathOf(k.attr("url"));
        else if (k.attr("x:id") == "dataPath") c.data = k.attr("url");
        else if (k.attr("x:id") == "format" && k.num("sampleRate") > 0) c.seconds = k.num("frameCount") / k.num("sampleRate");
      }
      media[id] = c;
    });
  }

  // ---- devices
  void insert(const XmlNode& slot, bool instrument, std::vector<FDevice>& out) {
    FDevice d;
    d.instrument = instrument;
    d.on = slot.attr("bypass") != "1";
    const XmlNode* ghost = xid(slot, "ghostData");
    const XmlNode* cls = ghost ? xid(*ghost, "classInfo") : xid(slot, "classInfo");
    const XmlNode* dd = xid(slot, "deviceData");
    d.name = dd ? dd->attr("name") : "";
    if (d.name.empty() && cls) d.name = cls->attr("name");
    if (d.name.empty()) return;
    const std::string sub = cls ? cls->attr("subCategory") + " " + cls->attr("category") : "";
    const XmlNode* pp = xid(slot, "presetPath");
    const std::string preset = pp ? pp->attr("text") : "";
    std::string format = sub.find("VST3") != std::string::npos || endsIn(preset, ".vstpreset") ? "vst3" : sub.find("VST2") != std::string::npos || endsIn(preset, ".fxp") ? "vst2"
                       : sub.find("AudioUnit") != std::string::npos ? "au" : "";
    if (format.empty()) { d.kind = "studioone:" + d.name; out.push_back(std::move(d)); return; }
    d.kind = "daw:plugin";
    d.plugFormat = format;
    if (cls) d.plugId = cls->attr("classID");
    d.plugId.erase(std::remove_if(d.plugId.begin(), d.plugId.end(), [](char c) { return !std::isxdigit((unsigned char)c); }), d.plugId.end());
    std::string s, e;
    if (deep && format == "vst3" && zip.get(preset, 64u << 20, s, e)) vstPreset(s, d);
    if (d.plugState.empty()) d.text["state"] = "unread";
    out.push_back(std::move(d));
  }
  // Steinberg's preset file: "VST3", a version, the class, where the list of its parts is; "Comp" and "Cont" are the settings
  static void vstPreset(const std::string& s, FDevice& d) {
    auto le = [&](size_t at, int n) { uint64_t v = 0; for (int i = 0; i < n && at + i < s.size(); ++i) v |= (uint64_t)(uint8_t)s[at + i] << (8 * i); return v; };
    if (s.size() < 48 || s.compare(0, 4, "VST3") != 0) return;
    if (d.plugId.size() != 32) d.plugId = s.substr(8, 32);
    const uint64_t list = le(40, 8);
    if (list > s.size() - 8 || s.compare((size_t)list, 4, "List") != 0) return;
    const uint64_t n = std::min<uint64_t>(le((size_t)list + 4, 4), 64);
    for (uint64_t i = 0; i < n; ++i) {
      const size_t at = (size_t)list + 8 + (size_t)i * 20;
      if (at + 20 > s.size()) return;
      const uint64_t from = le(at + 4, 8), len = le(at + 12, 8);
      if (from > s.size() || len > s.size() - from) continue;
      if (s.compare(at, 4, "Comp") == 0) d.plugState = s.substr((size_t)from, (size_t)len);
      else if (s.compare(at, 4, "Cont") == 0) d.plugControl = s.substr((size_t)from, (size_t)len);
    }
  }
  void inserts(const XmlNode& channel, std::vector<FDevice>& out) {
    for (const char* rack : {"Inserts", "PostFaderInserts"})
      if (const XmlNode* r = xid(channel, rack))
        for (auto& slot : r->kids) if (slot.name == "Attributes" && slot.attr("x:id").empty()) insert(slot, false, out);
  }
  static std::string uidOf(const XmlNode& n, const char* id = "uniqueID") { const XmlNode* u = xid(n, id); return u ? u->attr("uid") : ""; }
  static std::string target(const XmlNode& n) {  // where it plays: "{uid}/Input"
    const XmlNode* d = xid(n, "destination");
    if (!d) return "";
    const std::string o = d->attr("objectID");
    return o.substr(0, o.find('/'));
  }
  void level(const XmlNode& ch, FTrack& t) {
    t.vol = std::clamp(ch.num("gain", 1), 0.0, 4.0);
    t.pan = std::clamp((ch.num("pan", 0.5) - 0.5) * 2, -1.0, 1.0);
    t.mute = ch.attr("mute") == "1";
    t.solo = ch.attr("solo") == "1";
  }

  // ---- clips
  void notes(const Clip& m, const XmlNode& part, FClip& c) {
    std::string entry = m.data.rfind("media:///", 0) == 0 ? m.data.substr(9) : "";
    std::string bytes, e;
    const int transpose = (int)part.num("transpose");
    auto note = [&](double s, double l, double p, double v, bool mute) {
      FNote n;
      n.s = s;
      n.l = l;
      n.p = std::clamp((int)p + transpose, 0, 127);
      n.v = std::clamp(v, 0.0, 1.0);
      n.mute = mute;
      c.notes.push_back(n);
    };
    if (!entry.empty() && endsIn(entry, ".musicx") && zip.get(entry, 64u << 20, bytes, e)) {
      Ubj u{bytes};
      const Val root = u.value();
      if (u.full) { ++tooBig; return; }
      if (u.bad) ++damaged;  // keep complete events read before the damage
      if (const Val* ev = root.get("events")) for (const Val& n : ev->a) if (n.get("pitch")) note(n.num("start"), n.num("length", 0.25), n.num("pitch", 60), n.num("velocity", 0.8), n.num("mute") != 0);
      if (const Val* env = root.get("envelopes")) for (const Val& l : env->a) {
        const std::string id = l.str("identity");
        if (id.rfind("Control/", 0) != 0) continue;
        const int cc = std::atoi(id.c_str() + 8);
        if (cc < 0 || cc > 128) continue;
        const Val* pts = l.get("events");
        if (!pts) continue;
        std::vector<FPt> out;
        for (const Val& p : pts->a) if (p.num("start") >= 0) out.push_back({p.num("start"), std::clamp(p.num("value"), 0.0, 1.0), false});
        if (!out.empty()) c.ccs[cc == 128 ? "pb" : std::to_string(cc)] = std::move(out);
      }
    } else if (!entry.empty() && endsIn(entry, ".pattern")) ++patterns;
    else walk(part, [&](const XmlNode& n) { if (n.name == "NoteEvent") note(n.num("start"), n.num("length", 0.25), n.num("pitch", 60), n.num("velocity", 0.8), n.attr("mute") == "1"); });
  }
  void events(const XmlNode& track, FTrack& t) {
    const XmlNode* list = xid(track, "Events");
    if (const XmlNode* layers = xid(track, "Layers")) {  // takes: the one that shows
      const int active = (int)track.num("activeLayer");
      int i = 0;
      for (auto& l : layers->kids) {
        if ((int)l.num("id", i++) == active) list = xid(l, "Events");
        else ++takes;
      }
    }
    if (!list) return;
    for (auto& ev : list->kids) {
      const bool sound = ev.name == "AudioEvent", part = ev.name == "MusicPart" || ev.name == "MusicPatternPart" || ev.name == "NotePart";
      if (!sound && !part) continue;
      const bool sec = ev.attr("timeFormat") == "0";
      FClip c;
      c.midi = part;
      c.name = ev.attr("name");
      c.mute = ev.attr("mute") == "1";
      c.color = colorOf(ev.attr("color"));
      c.start = ev.num("start");
      c.len = sec ? ev.num("length") / spb : ev.num("length");
      c.off = sec ? ev.num("offset") / spb : ev.num("offset");
      auto m = media.find(ev.attr("clipID"));
      const Clip clip = m == media.end() ? Clip() : m->second;
      if (part) {
        notes(clip, ev, c);
        if (c.len <= 0) for (auto& n : c.notes) c.len = std::max(c.len, n.s + n.l - c.off);
      } else {
        if (c.len <= 0) c.len = clip.seconds / spb;
        if (deep) c.file = findSound(P.folder, clip.file, c.fileName);
        else c.fileName = clip.file.substr(clip.file.rfind('/') + 1);
        if (c.fileName.empty()) continue;
        if (c.name.empty()) c.name = c.fileName;
        if (ev.attr("speed") != "" && std::fabs(ev.num("speed", 1) - 1) > 1e-6) ++fades;
      }
      if (c.len > 0) t.clips.push_back(std::move(c));
    }
  }

  void tracks(const XmlNode& list, int parent) {
    for (auto& n : list.kids) {
      const bool folder = n.name == "FolderTrack";
      if (!folder && n.name != "MediaTrack" && n.name != "AudioTrack" && n.name != "MusicTrack" && n.name != "InstrumentTrack") continue;
      FTrack t;
      t.id = n.attr("trackID", "s1" + std::to_string(P.tracks.size()));
      t.name = n.attr("name");
      t.color = colorOf(n.attr("color"));
      t.parent = parent;
      const bool midi = n.attr("mediaType") == "Music" || n.name == "MusicTrack" || n.name == "InstrumentTrack";
      t.kind = folder ? FTrack::Group : midi ? FTrack::Midi : FTrack::Audio;
      std::string channel = uidOf(n, "channelID");
      if (auto c = channels.find(channel); c != channels.end()) {
        const XmlNode& ch = *c->second;
        level(ch, t);
        if (ch.name == "MusicTrackChannel") {  // notes go to an instrument, which has a channel of its own in the mixer
          inserts(ch, t.devices);
          const std::string synth = target(ch);
          if (auto s = synths.find(synth); s != synths.end()) insert(*s->second, true, t.devices);
          channel.clear();
          for (auto& [uid, x] : channels) if (x->name == "AudioSynthChannel" && x->attr("label") == ch.attr("label")) channel = uid;
          if (channel.empty()) for (auto& [uid, x] : channels) if (x->name == "AudioSynthChannel" && !byChannel.count(uid)) { channel = uid; break; }
          if (auto x = channels.find(channel); x != channels.end() && !byChannel.count(channel)) {
            const double g = t.vol;
            const bool mute = t.mute;
            level(*x->second, t);
            t.vol *= g;
            t.mute = t.mute || mute;
            inserts(*x->second, t.devices);
          }
        } else inserts(ch, t.devices);
      }
      if (!channel.empty()) byChannel.emplace(channel, (int)P.tracks.size());
      if (!folder) events(n, t);
      const int me = (int)P.tracks.size();
      P.tracks.push_back(std::move(t));
      if (folder) if (const XmlNode* in = xid(n, "Tracks")) tracks(*in, me);
    }
  }

  bool run(std::string& err) {
    const XmlNode* song = xml("Song/song.xml");
    const XmlNode* root = song ? xid(*song, "Root") : nullptr;
    if (!root) { err = "is not a Studio One song"; return false; }
    if (const XmlNode* m = xml("metainfo.xml"))
      for (auto& a : m->kids) if (a.attr("id") == "Document:Generator") { const std::string g = a.attr("value"); P.app = g.substr(0, g.find('/')); }
    if (const XmlNode* tm = deepFind(*root, "TempoMap")) {
      bool first = true;
      for (auto& s : tm->kids) {
        if (s.name != "TempoMapSegment") continue;
        const double sec = s.num("tempo", 0.5);
        if (sec < 0.05 || sec > 6) continue;
        if (first) { P.bpm = 60 / sec; spb = sec; first = false; }
        else P.tempo.push_back({s.num("start"), 60 / sec, false});
      }
      P.tempoRamp0 = false;
    }
    if (const XmlNode* sm = deepFind(*root, "TimeSignatureMap")) {
      bool first = true;
      for (auto& s : sm->kids) {
        const int n = std::clamp((int)s.num("numerator", 4), 1, 64), d = std::clamp((int)s.num("denominator", 4), 1, 64);
        if (first) { P.sigN = n; P.sigD = d; first = false; }
        else P.sigs.push_back({s.num("start"), n, d});
      }
    }
    pool();
    for (const char* part : {"Devices/audiomixer.xml", "Devices/musictrackdevice.xml"})
      if (const XmlNode* m = xml(part))
        walk(*m, [&](const XmlNode& g) {
          if (g.name != "ChannelGroup") return;
          for (auto& c : g.kids) if (const std::string id = uidOf(c); !id.empty()) { channels[id] = &c; kindOf[id] = g.attr("name"); }
        });
    if (const XmlNode* s = xml("Devices/audiosynthfolder.xml"))
      walk(*s, [&](const XmlNode& n) {
        std::string id = uidOf(n);
        if (id.empty()) id = uidOf(n, "deviceID");
        if (!id.empty() && (xid(n, "ghostData") || xid(n, "deviceData"))) synths[id] = &n;
      });
    const XmlNode* list = xid(*root, "Tracks");
    if (!list) { err = "has no tracks"; return false; }
    tracks(*list, -1);

    // groups and effect channels of the mixer, then where everything plays
    std::string master;
    for (auto& [id, c] : channels) {
      const std::string g = kindOf[id];
      if (g == "AudioOutput" && c->attr("label") != "2TrackIn" && master.empty() && c->attr("mute") != "1") {
        master = id;
        P.masterVol = std::clamp(c->num("gain", 1), 0.0, 4.0);
        inserts(*c, P.masterDevices);
      }
      if ((g == "AudioGroup" || g == "AudioEffect") && !byChannel.count(id)) {
        FTrack t;
        t.id = id;
        t.name = c->attr("label");
        t.color = colorOf(c->attr("color"));
        t.kind = g == "AudioEffect" ? FTrack::Return : FTrack::Audio;  // a bus: other tracks play into it
        level(*c, t);
        inserts(*c, t.devices);
        byChannel[id] = (int)P.tracks.size();
        P.tracks.push_back(std::move(t));
      }
    }
    std::vector<int> returns;
    for (size_t i = 0; i < P.tracks.size(); ++i) if (P.tracks[i].kind == FTrack::Return) returns.push_back((int)i);
    for (auto& [id, i] : byChannel) {
      auto c = channels.find(id);
      if (c == channels.end()) continue;
      FTrack& t = P.tracks[(size_t)i];
      if (auto to = byChannel.find(target(*c->second)); to != byChannel.end() && to->second != i) t.out = to->second;
      t.sends.assign(returns.size(), 0);
      t.sendPre.assign(returns.size(), false);
      if (const XmlNode* sends = xid(*c->second, "Sends"))
        for (auto& s : sends->kids) {
          auto to = byChannel.find(target(s));
          if (to == byChannel.end() || s.attr("bypass") == "1") continue;
          for (size_t r = 0; r < returns.size(); ++r) if (returns[r] == to->second) {
            t.sends[r] = std::clamp(s.num("level"), 0.0, 1.0);
            t.sendPre[r] = s.attr("prefader") == "1";
          }
        }
    }
    if (const XmlNode* mk = deepFind(*root, "MarkerTrack"))
      walk(*mk, [&](const XmlNode& m) {
        const std::string type = m.attr("markerType");
        if (m.name == "MarkerEvent" && type != "2" && type != "3") P.markers.push_back({m.num("start"), m.attr("name"), 0});
      });
    for (auto& e : zip.entries()) if (endsIn(e.name, ".envelopex")) ++envelopes;
    if (envelopes) P.notes.push_back(std::to_string(envelopes) + " automation lanes");
    if (patterns) P.notes.push_back(std::to_string(patterns) + " pattern parts");
    if (tooBig) P.notes.push_back("notes of " + std::to_string(tooBig) + " parts too big to read");
    if (damaged) P.notes.push_back(damaged == 1 ? "part of a damaged performance" : "parts of " + std::to_string(damaged) + " damaged performances");
    if (takes) P.notes.push_back(std::to_string(takes) + " other takes");
    if (fades) P.notes.push_back("speed of " + std::to_string(fades) + " audio events");
    P.notes.push_back("fades and gain of audio events");
    if (P.tracks.empty()) { err = "has no tracks"; return false; }
    return true;
  }
};
}  // namespace

bool isStudioOneProject(const std::string& path) { return endsIn(path, ".song"); }

bool readStudioOne(const std::string& path, Project& out, std::string& err, bool deep) {
  out = Project();
  std::string bytes;
  if (!readBytes(path, bytes)) { err = "cannot be read"; return false; }
  const fs::path file = fs::u8path(path);
  out = Project();
  out.app = "Studio One";
  out.name = utf8(file.stem());
  out.file = path;
  out.folder = utf8(fs::absolute(file).parent_path());
  Reader r{out, deep};
  if (!r.zip.open(bytes, err, true)) return false;
  return r.run(err);
}

}  // namespace fn::imports
