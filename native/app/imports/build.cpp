// Fortuan Native: builds a Fortuan song from a neutral project (see build.h).
#include "imports/build.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <unordered_map>

#include "core/track_presets.h"
#include "devices/catalog.h"
#include "devices/song_link.h"
#include "edits.h"
#include "files/audio.h"
#include "imports/als_read.h"
#include "rest/rest.h"
#include "samples/library.h"
#include "song/knobs.h"
#include "song/song.h"

namespace fs = std::filesystem;

namespace fn::imports {
namespace {
using fm::Value;

// a path as UTF-8 text (never the system's own code page)
std::string U(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }
fm::KeyId K(const char* k) { return fm::key(k); }
Value N(double v) { return Value::num(v); }
double r6(double v) { return std::round(v * 1e6) / 1e6; }

std::string colorText(uint32_t c, const char* def) {
  if (!c) return def;
  char b[16];
  std::snprintf(b, sizeof b, "#%06x", (unsigned)(c & 0xffffff));
  return b;
}

struct Piece { double start, len, off; };
// a clip whose content goes round: one piece for each round, the first from where it starts
std::vector<Piece> pieces(const FClip& c) {
  std::vector<Piece> out;
  const double loop = c.loopB - c.loopA;
  if (!c.loop || loop < 1 / 64.0) return {{c.start, c.len, c.off}};
  double at = c.start, left = c.len, off = std::clamp(c.off, c.loopA, c.loopB - 1e-9);
  while (left > 1e-6 && out.size() < 1024) {
    const double n = std::min(left, c.loopB - off);
    out.push_back({at, n, off});
    at += n;
    left -= n;
    off = c.loopA;
  }
  return out;
}

// a line between two dots of f (the file's value -> our dial's travel), as straight pieces
void straight(const std::function<double(double)>& f, double a, double b, std::vector<double>& at, int depth = 0) {
  const double m = (a + b) / 2;
  bool ok = depth >= 5 || b - a < 1 / 16.0;
  if (!ok) ok = std::fabs(f(m) - (f(a) + f(b)) / 2) <= 0.01 && std::fabs(f((a + m) / 2) - (f(a) * 3 + f(b)) / 4) <= 0.01;
  if (ok) { at.push_back(b); return; }
  straight(f, a, m, at, depth + 1);
  straight(f, m, b, at, depth + 1);
}

Value dots(const std::vector<FPt>& pts, const std::function<double(double)>& norm, double& end) {
  std::vector<Value> out;
  auto put = [&](double b, double n, bool hold) {
    fm::ObjBuilder o;
    o.set(K("b"), N(r6(std::max(0.0, b))));
    o.set(K("v"), N(std::round(std::clamp(n, 0.0, 1.0) * 1e4) / 1e4));
    if (hold) o.set(K("s"), Value::str("h"));
    out.push_back(o.build());
    end = std::max(end, b);
  };
  for (size_t i = 0; i < pts.size(); ++i) {
    const FPt& q = pts[i];
    if (i > 0 && !pts[i - 1].hold && q.b - pts[i - 1].b > 1e-6) {  // straight in the file's unit: bent on our dial's scale
      const FPt& a = pts[i - 1];
      auto line = [&](double t) { return norm(a.v + (q.v - a.v) * (t - a.b) / (q.b - a.b)); };
      std::vector<double> at;
      straight(line, a.b, q.b, at);
      at.pop_back();
      for (double t : at) put(t, line(t), false);
    }
    put(q.b, norm(q.v), q.hold);
  }
  return fm::makeArr(std::move(out));
}

// the automation id a device's knob has in the file, anywhere in a chain
const FDevice* ownerOf(const std::vector<FDevice>& chain, const std::string& id, std::string& name) {
  for (auto& d : chain) {
    if (auto k = d.knob.find(id); k != d.knob.end()) { name = k->second; return &d; }
    for (auto& ch : d.chains) if (const FDevice* x = ownerOf(ch.devices, id, name)) return x;
  }
  return nullptr;
}

std::string base64(const std::string& d) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string o;
  for (size_t i = 0; i < d.size(); i += 3) {
    const uint32_t a = (uint8_t)d[i], b = i + 1 < d.size() ? (uint8_t)d[i + 1] : 0, c = i + 2 < d.size() ? (uint8_t)d[i + 2] : 0, v = a << 16 | b << 8 | c;
    o += t[v >> 18];
    o += t[(v >> 12) & 63];
    o += i + 1 < d.size() ? t[(v >> 6) & 63] : '=';
    o += i + 2 < d.size() ? t[v & 63] : '=';
  }
  return o;
}

std::string many(size_t n, const char* one, const char* more) { return std::to_string(n) + " " + (n == 1 ? one : more); }
}  // namespace

bool build(const Project& P, Built& B, std::string& err) {
  B = Built();
  Report& R = B.report;
  R.app = P.app;
  for (auto& n : P.notes) R.notes.push_back("Not carried: " + n);
  if (P.tracks.empty()) { err = "has no tracks"; return false; }
  const double bps = P.bpm / 60;
  (void)bps;

  // ---- ids first: sends and groups point at tracks
  std::vector<std::string> ids;
  std::vector<int> returns;
  for (size_t i = 0; i < P.tracks.size(); ++i) {
    ids.push_back(trackId((int)i));
    if (P.tracks[i].kind == FTrack::Return) returns.push_back((int)i);
  }
  bool anyArranged = false, anyLaunch = false;
  for (auto& t : P.tracks) for (auto& c : t.clips) (c.scene < 0 ? anyArranged : anyLaunch) = true;
  // a set that lives in the launcher only: its scenes are laid out one after the other, each a section
  const bool layScenes = !anyArranged && anyLaunch;
  std::vector<double> sceneAt, sceneLen;
  if (layScenes) {
    int rows = 0;
    for (auto& t : P.tracks) for (auto& c : t.clips) rows = std::max(rows, c.scene + 1);
    sceneLen.assign(rows, 0);
    const double bar = P.sigN * 4.0 / P.sigD;
    for (auto& t : P.tracks) for (auto& c : t.clips) if (c.scene >= 0) sceneLen[c.scene] = std::max(sceneLen[c.scene], c.loop ? c.loopB - c.loopA : c.len);
    double at = 0;
    for (int i = 0; i < rows; ++i) {
      sceneAt.push_back(at);
      if (sceneLen[i] > 0) sceneLen[i] = std::max(bar, std::ceil(sceneLen[i] / bar - 1e-6) * bar);
      at += sceneLen[i];
    }
  }

  Value pauto = fm::emptyObj();
  double end = 16;
  size_t launcherLeft = 0, transposed = 0, autoLeft = 0, chance = 0, noteFx = 0;
  std::vector<Value> tracks;
  for (size_t ti = 0; ti < P.tracks.size(); ++ti) {
    const FTrack& t = P.tracks[ti];
    const std::string& id = ids[ti];
    const char* kind = t.kind == FTrack::Midi ? "inst" : t.kind == FTrack::Audio ? "audio" : t.kind == FTrack::Group ? "group" : "return";
    fm::ObjBuilder b;
    b.set(K("id"), Value::str(id));
    b.set(K("kind"), Value::str(kind));
    b.set(K("name"), Value::str(t.name.empty() ? (t.kind == FTrack::Group ? "Group" : t.kind == FTrack::Return ? "Return" : t.kind == FTrack::Midi ? "Instrument" : "Audio") : t.name));
    b.set(K("color"), Value::str(colorText(t.color, t.kind == FTrack::Midi ? "#7a8bff" : "#4cc9f0")));
    if (t.parent >= 0 && t.parent < (int)ids.size() && t.kind != FTrack::Return) b.set(K("grp"), Value::str(ids[t.parent]));
    b.set(K("vol"), N(std::clamp(t.vol, 0.0, 2.0)));
    b.set(K("pan"), N(std::clamp(t.pan, -1.0, 1.0)));
    b.set(K("mute"), Value::boolean(t.mute));
    b.set(K("solo"), Value::boolean(t.solo));
    if (t.kind != FTrack::Return && !returns.empty()) {
      fm::ObjBuilder lv;
      for (size_t s = 0; s < returns.size() && s < t.sends.size(); ++s) lv.set(fm::key(ids[returns[s]].c_str()), N(std::clamp(t.sends[s], 0.0, 1.0)));
      b.set(K("sends"), lv.build());
    }

    // ---- devices
    std::vector<Made> made;
    translateChain(t.devices, t.kind == FTrack::Midi, made, R);
    std::vector<Value> fx;
    Value inst;
    std::map<int, int> keys;
    for (Made& m : made) {
      if (m.inst) {
        if (t.kind != FTrack::Midi || inst.isObj()) continue;  // one instrument on a track, and only where notes are
        inst = m.value;
        keys = m.keys;
      } else if (m.noteFx) { ++noteFx; continue; }
      else fx.push_back(m.value);
      for (auto& s : m.sounds) B.sounds.push_back({(int)ti, s});
      if (!m.plugKey.empty() && !m.plugState.empty()) B.plugStates.push_back({m.plugKey, m.plugState});
    }
    if (t.kind == FTrack::Midi && !inst.isObj())
      if (const dev::DeviceDef* keysDef = dev::Catalog::get().inst("keys")) {
        inst = dev::newInst(*keysDef);
        if (t.devices.empty()) R.notes.push_back("\"" + t.name + "\" had no instrument: plays Soft keys");
      }
    if (inst.isObj()) b.set(K("inst"), inst);
    b.set(K("fx"), fm::makeArr(std::vector<Value>(fx)));

    // ---- clips
    std::vector<Value> clips;
    for (const FClip& c0 : t.clips) {
      FClip c = c0;
      if (c.scene >= 0) {
        if (!layScenes) { ++launcherLeft; continue; }
        if (c.scene >= (int)sceneAt.size() || sceneLen[c.scene] <= 0) continue;
        c.start = sceneAt[c.scene];
        if (c.loop) c.len = sceneLen[c.scene];  // it goes round for the scene's length; a one-shot plays once
        else c.len = std::min(c.len, sceneLen[c.scene]);
      }
      if (c.midi) {
        if (t.kind != FTrack::Midi) continue;
        for (const Piece& p : pieces(c)) {
          std::vector<song::Song::ENote> notes;
          for (const FNote& n : c.notes) {
            if (n.s + n.l <= p.off + 1e-6 || n.s >= p.off + p.len - 1e-6) continue;
            song::Song::ENote e;
            e.s = n.s;
            e.l = std::max(1 / 64.0, n.l);
            e.p = n.p;
            if (auto k = keys.find(n.p); k != keys.end()) e.p = k->second;
            e.v = n.v;
            e.m = n.mute;
            if (n.chance < 0.999) ++chance;
            notes.push_back(e);
          }
          fm::ObjBuilder o;
          o.set(K("id"), Value::str(fm::edits::newId()));
          o.set(K("name"), Value::str(c.name.empty() ? "Clip" : c.name));
          o.set(K("start"), N(r6(p.start)));
          o.set(K("len"), N(r6(p.len)));
          o.set(K("off"), N(r6(p.off)));
          R.notesN += (int)notes.size();
          o.set(K("notes"), song::Song::notesValue(notes));
          if (c.mute) o.set(K("mute"), Value::boolean(true));
          clips.push_back(o.build());
          ++R.clips;
          end = std::max(end, p.start + p.len);
        }
        continue;
      }
      if (t.kind != FTrack::Audio) continue;
      if (c.file.empty()) { ++R.soundsMissing; R.missing.push_back(c.fileName); continue; }
      if (std::fabs(c.pitch) > 0.005) ++transposed;
      double shift = 0;  // content beats may begin before the recording: our clips count from 0
      if (c.warped) for (auto& w : c.warp) shift = std::max(shift, -w.beat);
      if (c.off + shift < 0) shift = -c.off;
      const std::vector<Piece> ps = pieces(c);
      for (size_t i = 0; i < ps.size(); ++i) {
        AudioAsk a;
        a.track = (int)ti;
        a.file = c.file;
        a.name = c.name;
        a.start = ps[i].start;
        a.len = ps[i].len;
        a.off = ps[i].off + shift;
        a.fi = i == 0 ? c.fi : 0;
        a.fo = i + 1 == ps.size() ? c.fo : 0;
        a.mute = c.mute;
        a.gainDb = c.gain <= 1e-4 ? -80 : 20 * std::log10(c.gain);
        a.warped = c.warped && c.warp.size() >= 2;
        a.mode = c.warpMode;
        a.color = c.color;
        if (a.warped) for (auto& w : c.warp) a.warp.push_back({w.sec, w.beat + shift});
        B.audio.push_back(std::move(a));
        ++R.clips;
        end = std::max(end, ps[i].start + ps[i].len);
      }
    }
    b.set(K("clips"), fm::makeArr(std::move(clips)));

    // ---- automation
    std::vector<std::string> shown;
    for (const FAuto& a : t.autos) {
      std::string pid;
      std::function<double(double)> norm;
      song::Knob knob;
      if (a.target == "vol") { pid = "t:" + id + ":vol"; knob.kind = song::Knob::Vol; norm = [knob](double v) { return knob.norm(v); }; }
      else if (a.target == "pan") { pid = "t:" + id + ":pan"; knob.kind = song::Knob::Pan; norm = [knob](double v) { return knob.norm(v); }; }
      else if (a.target.rfind("send:", 0) == 0) {
        const size_t s = (size_t)std::atoi(a.target.c_str() + 5);
        if (s >= returns.size() || t.kind == FTrack::Return) { ++autoLeft; continue; }
        pid = "t:" + id + ":sd-" + ids[returns[s]];
        knob.kind = song::Knob::Send;
        norm = [](double v) { return v <= 0.00035 ? 0.0 : std::clamp(v, 0.0, 1.0); };
      } else {
        std::string name;
        const FDevice* d = ownerOf(t.devices, a.target, name);
        const Made* m = nullptr;
        const Link* l = nullptr;
        if (d) for (auto& x : made) if (x.src == d) { m = &x; for (auto& q : x.links) if (q.from == name) l = &q; }
        const dev::DeviceDef* def = m && l ? dev::Catalog::get().find(std::string(m->inst ? m->value.get("preset").str() : m->value.get("type").str()), m->inst) : nullptr;
        const dev::ParamDef* pd = def ? def->param(l->key) : nullptr;
        if (!pd || (m->inst && !inst.isObj())) { ++autoLeft; continue; }
        pid = m->inst ? "i:" + id + ":" + l->key : "f:" + id + ":" + m->id + ":" + l->key;
        norm = [pd, conv = l->conv](double v) { return std::clamp(pd->toNorm(std::clamp(conv(v), std::min(pd->lo, pd->hi), std::max(pd->lo, pd->hi))), 0.0, 1.0); };
      }
      pauto = fm::objWith(pauto, fm::key(pid.c_str()), dots(a.pts, norm, end));
      shown.push_back("p:" + pid);
      ++R.autos;
    }
    if (!shown.empty()) {
      std::vector<Value> L;
      for (auto& k : shown) L.push_back(Value::str(k));
      b.set(K("lanes"), fm::makeArr(std::move(L)));
    }
    tracks.push_back(b.build());
    ++R.tracks;
  }

  // ---- the Master
  std::vector<Value> mfx;
  {
    std::vector<Made> made;
    translateChain(P.masterDevices, false, made, R);
    for (Made& m : made) {
      if (m.inst || m.noteFx) continue;
      mfx.push_back(m.value);
      if (!m.plugKey.empty() && !m.plugState.empty()) B.plugStates.push_back({m.plugKey, m.plugState});
    }
    for (const FAuto& a : P.masterAutos) {
      std::string name;
      const FDevice* d = ownerOf(P.masterDevices, a.target, name);
      const Made* m = nullptr;
      const Link* l = nullptr;
      if (d) for (auto& x : made) if (x.src == d && !x.inst) { m = &x; for (auto& q : x.links) if (q.from == name) l = &q; }
      const dev::DeviceDef* def = m && l ? dev::Catalog::get().fx(std::string(m->value.get("type").str())) : nullptr;
      const dev::ParamDef* pd = def ? def->param(l->key) : nullptr;
      if (!pd) { ++autoLeft; continue; }
      const std::string pid = std::string("f:") + dev::kMasterId + ":" + m->id + ":" + l->key;
      pauto = fm::objWith(pauto, fm::key(pid.c_str()),
                          dots(a.pts, [pd, conv = l->conv](double v) { return std::clamp(pd->toNorm(std::clamp(conv(v), std::min(pd->lo, pd->hi), std::max(pd->lo, pd->hi))), 0.0, 1.0); }, end));
      ++R.autos;
    }
  }

  fm::ObjBuilder S;
  S.set(K("bpm"), N(P.bpm));
  if (P.sigN != 4 || P.sigD != 4) { S.set(K("sigN"), N(P.sigN)); S.set(K("sigD"), N(P.sigD)); }
  if (std::fabs(P.masterVol - 1) > 1e-4) S.set(K("master"), N(P.masterVol <= 0.001 ? -60 : std::clamp(20 * std::log10(P.masterVol), -60.0, 6.0)));
  S.set(K("tracks"), fm::makeArr(std::move(tracks)));
  if (!mfx.empty()) S.set(K("mfx"), fm::makeArr(std::move(mfx)));
  if (pauto.size()) S.set(K("pauto"), pauto);
  // tempo changes: the file's dots are joined by straight lines; two dots on one beat are a jump
  if (!P.tempo.empty()) {
    struct T { double b, v; bool ramp; };
    std::vector<T> in{{0, P.bpm, true}}, out;
    for (auto& q : P.tempo) in.push_back({q.b, q.bpm, true});
    for (size_t i = 0; i < in.size(); ++i) {
      T q = in[i];
      if (i + 1 < in.size() && std::fabs(in[i + 1].b - q.b) < 1e-9) {  // this one only ends the line before the jump
        if (!out.empty() && std::fabs(out.back().v - q.v) < 1e-6) { out.back().ramp = false; continue; }
        q.b = std::max(out.empty() ? 0 : out.back().b + 1 / 128.0, q.b - 1 / 64.0);
        q.ramp = false;
      }
      if (!out.empty() && q.b <= out.back().b + 1e-9) { out.back().v = q.v; continue; }
      out.push_back(q);
    }
    for (size_t i = 0; i + 1 < out.size(); ++i) if (std::fabs(out[i].v - out[i + 1].v) < 1e-6) out[i].ramp = false;
    if (!out.empty()) out.back().ramp = false;
    std::vector<Value> pts;
    for (size_t i = 1; i < out.size(); ++i) {
      fm::ObjBuilder o;
      o.set(K("b"), N(r6(out[i].b)));
      o.set(K("bpm"), N(out[i].v));
      o.set(K("ramp"), Value::boolean(out[i].ramp));
      pts.push_back(o.build());
    }
    if (!pts.empty()) { S.set(K("tempo"), fm::makeArr(std::move(pts))); S.set(K("tempoRamp0"), Value::boolean(out[0].ramp)); }
  }
  if (!P.sigs.empty()) {
    std::vector<Value> out;
    for (auto& q : P.sigs) {
      fm::ObjBuilder o;
      o.set(K("b"), N(q.b));
      o.set(K("n"), N(q.n));
      o.set(K("d"), N(q.d));
      out.push_back(o.build());
    }
    S.set(K("sigs"), fm::makeArr(std::move(out)));
  }
  if (!P.markers.empty()) {
    std::vector<Value> out;
    for (auto& q : P.markers) {
      fm::ObjBuilder o;
      o.set(K("id"), Value::str(fm::edits::newId()));
      o.set(K("name"), Value::str(q.name.empty() ? "Marker" : q.name));
      o.set(K("b"), N(q.b));
      out.push_back(o.build());
    }
    S.set(K("markers"), fm::makeArr(std::move(out)));
  }
  if (layScenes) {
    std::vector<Value> out;
    for (size_t i = 0; i < sceneAt.size(); ++i) {
      if (sceneLen[i] <= 0) continue;
      fm::ObjBuilder o;
      o.set(K("id"), Value::str(fm::edits::newId()));
      const std::string nm = i < P.scenes.size() ? P.scenes[i].name : "";
      o.set(K("name"), Value::str(nm.empty() ? "Scene " + std::to_string(i + 1) : nm));
      o.set(K("start"), N(sceneAt[i]));
      o.set(K("len"), N(sceneLen[i]));
      o.set(K("color"), Value::str("#4cc9f0"));
      out.push_back(o.build());
    }
    if (!out.empty()) S.set(K("sections"), fm::makeArr(std::move(out)));
    R.notes.insert(R.notes.begin(), "No arrangement in the set: its scenes follow each other as sections");
  }
  B.song = S.build();

  if (launcherLeft) R.notes.push_back("Not carried yet: " + many(launcherLeft, "clip", "clips") + " of Session view");
  if (transposed) R.notes.push_back("Transpose of " + many(transposed, "audio clip", "audio clips") + " not carried");
  if (autoLeft) R.notes.push_back("Not carried: automation of " + many(autoLeft, "knob", "knobs") + " without a dial here");
  if (chance) R.notes.push_back("Note chance not carried: every note plays");
  if (noteFx) R.notes.push_back(many(noteFx, "MIDI effect", "MIDI effects") + " left out");
  R.sounds = (int)B.audio.size();
  return true;
}

std::unique_ptr<song::Song> makeSong(Built& B, const std::string& name, std::string& err) {
  auto s = std::make_unique<song::Song>();
  if (!s->openValue(B.song, name)) { err = "cannot be turned into a song"; return nullptr; }
  const std::string tmp = U(fs::temp_directory_path() / ("fortuan-import-" + fm::edits::newId()));
  std::error_code ec;
  fs::create_directories(fs::u8path(tmp), ec);
  std::string e2;
  s->writeAudio(tmp + "/audio", e2);  // the song's audio folder: what is added goes there
  std::unordered_map<std::string, std::string> bufs;  // several clips and pads can play one file
  std::set<std::string> unread;
  auto bufOf = [&](const std::string& file) {
    auto have = bufs.find(file);
    if (have == bufs.end()) {
      files::Pcm p;
      bool read = false;
      std::string low = U(fs::u8path(file).extension());
      for (char& ch : low) ch = (char)std::tolower((unsigned char)ch);
      if (low.rfind(".aif", 0) == 0) {  // AIFF, Live's own format on a Mac, through the Sample browser's reader
        smp::Pcm a;
        read = smp::decodeFile(file, a, 1e9, &e2);
        if (read) { p.sr = a.sr; p.L = std::move(a.L); if (a.ch > 1) p.R = std::move(a.R); }
      } else read = files::readAudio(file, p, e2);
      const std::string buf = read ? s->addAudio(p.L, p.R, p.sr, e2) : "";
      if (buf.empty()) unread.insert(U(fs::u8path(file).filename()));
      have = bufs.emplace(file, buf).first;
    }
    return have->second;
  };
  // the sounds of instruments: the marks the rules left become the ids of the stored sounds
  std::map<int, std::vector<std::pair<std::string, std::string>>> swap;
  for (auto& [track, snd] : B.sounds) swap[track].push_back({snd.mark, bufOf(snd.file)});
  for (auto& [track, map] : swap)
    s->editTrack(track, "Import", [&, m = map](Value& t) {
      t = fm::objWith(t, fm::key("inst"), trackpresets::reId(t.get("inst"), m));
      return true;
    });
  for (auto& a : B.audio) {
    const std::string buf = bufOf(a.file);
    if (buf.empty()) continue;
    const std::string id = s->addAudioClip(a.track, buf, a.start, a.name);
    if (id.empty()) continue;
    if (a.warped) {
      std::vector<song::WarpPt> w;
      for (auto& q : a.warp) w.push_back({q.sec, q.beat});
      s->setWarp(id, true, &w, false);
    }
    s->editClip(id, "Import", [&](Value& c) {
      c = fm::objWith(c, fm::key("len"), Value::num(a.len));
      c = fm::objWith(c, fm::key("off"), Value::num(a.off));
      if (a.fi > 0) c = fm::objWith(c, fm::key("fi"), Value::num(a.fi));
      if (a.fo > 0) c = fm::objWith(c, fm::key("fo"), Value::num(a.fo));
      if (a.mute) c = fm::objWith(c, fm::key("mute"), Value::boolean(true));
      if (std::fabs(a.gainDb) > 0.01) c = fm::objWith(c, fm::key("gain"), Value::num(std::clamp(a.gainDb, -80.0, 24.0)));
      if (a.warped && c.get("warp").isObj()) c = fm::objWith(c, fm::key("warp"), fm::objWith(c.get("warp"), fm::key("mode"), Value::str(a.mode)));
      return true;
    });
  }
  for (auto& [key, state] : B.plugStates) s->setPlugState(key, base64(state), true);
  rest::ensureZoneFiles(*s);
  if (!unread.empty()) {
    std::string o = many(unread.size(), "sound could not be read: ", "sounds could not be read: ");
    size_t i = 0;
    for (auto& n : unread) { if (i == 5) { o += " ..."; break; } o += (i ? ", " : "") + n; ++i; }
    B.report.notes.push_back(o);
  }
  s->store().restoreSteps({}, {});  // building it is not something to undo
  s->setUnsaved();                  // no .421 holds it yet
  return s;
}

std::string trackId(int index) { return "tim" + std::to_string(index); }

bool isForeign(const std::string& path) { return isAbletonSet(path); }
std::string foreignApp(const std::string& path) { return isAbletonSet(path) ? "Ableton Live" : ""; }

bool readForeign(const std::string& path, Project& out, std::string& err, bool deep) {
  if (isAbletonSet(path)) return readAbleton(path, out, err, deep);
  err = "is not a file of an app Fortuan reads";
  return false;
}

std::unique_ptr<song::Song> openForeign(const std::string& path, Report& rep, std::string& err) {
  Project p;
  if (!readForeign(path, p, err)) return nullptr;
  Built b;
  if (!build(p, b, err)) return nullptr;
  auto s = makeSong(b, p.name, err);
  rep = b.report;
  return s;
}

std::string toSongFile(const std::string& path, std::string& err, Report* rep) {
  std::error_code ec;
  const auto when = fs::last_write_time(fs::u8path(path), ec);
  const auto size = fs::file_size(fs::u8path(path), ec);
  const std::string key = std::to_string(std::hash<std::string>{}(path + "|" + std::to_string(size) + "|" + std::to_string((long long)when.time_since_epoch().count())));
  const fs::path dir = fs::temp_directory_path() / "fortuan-other-apps";
  fs::create_directories(dir, ec);
  const fs::path out = dir / (key + ".421");
  static std::unordered_map<std::string, Report> reports;
  if (fs::exists(out, ec) && fs::file_size(out, ec) > 0) {
    if (rep) if (auto r = reports.find(key); r != reports.end()) *rep = r->second;
    return U(out);
  }
  Report r;
  auto s = openForeign(path, r, err);
  if (!s) return "";
  if (!s->saveCopy(U(out), err, false)) return "";
  reports[key] = r;
  if (rep) *rep = r;
  return U(out);
}

}  // namespace fn::imports
