// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: other programs in the folder of a shared song (outside.h, together.h). First the files, for any thread; then what
// the app does with them: writing at Send, offers of what came back, taking one.
#include "together/outside.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

#include "../../model/json.h"
#include "../../model/zip.h"
#include "ai/net.h"
#include "arrange/arrange.h"
#include "cloud/keeper.h"
#include "core/app_core.h"
#include "core/track_presets.h"
#include "devices/dock.h"
#include "files/audio.h"
#include "files/files.h"
#include "frame/store.h"
#include "imports/als_read.h"
#include "imports/als_write.h"
#include "imports/build.h"
#include "imports/daw_read.h"
#include "pianoroll/midi_file.h"
#include "rest/dawproject.h"
#include "rest/rest.h"
#include "together/together.h"

namespace fn::together {
namespace fs = std::filesystem;
using fm::Value;
using imports::Role;
namespace {
fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string str(const fs::path& p) { auto s = p.generic_u8string(); return std::string(s.begin(), s.end()); }
std::string text(const Value& v) { return v.isStr() ? std::string(v.str()) : std::string(); }
std::string shaOf(const std::string& s) { return ai::sha256(s.data(), s.size()); }
std::string shortSha(const std::string& s) { return shaOf(s).substr(0, 16); }
bool ends(const std::string& s, const std::string& e) { return s.size() > e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0; }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c + 32); return s; }
template <class F> void each(const Value& o, F f) {
  if (const fm::ObjRep* r = o.obj()) for (uint32_t i = 0; i < r->size(); ++i) f(fm::keyText(r->keyAt(i)), r->valAt(i));
}
std::string tagOf(const fs::path& p) {
  std::error_code ec;
  const auto n = fs::file_size(p, ec);
  if (ec) return "";
  const auto t = fs::last_write_time(p, ec);
  return ec ? "" : std::to_string(n) + ":" + std::to_string((long long)t.time_since_epoch().count());
}
// a number as text; both sides of a half round the same way although another program wrote it with one digit less
std::string grid(double v, double step) { return std::to_string((long long)std::floor(v / step + 0.5 + 1e-3)); }
double secAt(const imports::FClip& c, double beat) {  // which second of the recording plays at this beat of the clip
  const auto& w = c.warp;
  if (w.size() < 2) return beat;
  size_t i = 1;
  while (i + 1 < w.size() && w[i].beat < beat) ++i;
  const double d = w[i].beat - w[i - 1].beat;
  return d > 1e-9 ? w[i - 1].sec + (beat - w[i - 1].beat) * (w[i].sec - w[i - 1].sec) / d : w[i].sec;
}
std::string soundToken(const imports::FClip& c) {  // "Take 2 a1b2c3.wav" -> "a1b2c3": the end is the recording's id in the song
  const std::string stem = str(u8(!c.file.empty() ? c.file : c.fileName).stem());
  const size_t at = stem.rfind(' ');
  return at == std::string::npos ? stem : stem.substr(at + 1);
}
std::string playsOf(const imports::FTrack& t) {
  std::vector<std::string> v;
  for (const imports::FClip& c : t.clips) {
    if (c.scene >= 0) continue;
    if (!c.midi) {
      std::string s = "a " + grid(c.start, 1e-3) + " " + grid(c.len, 1e-3) + " " + soundToken(c) + " " + grid(c.gain, 1e-2) + " " + grid(c.pitch, 1e-2) + " " + grid(c.fi, 1e-2) + " " + grid(c.fo, 1e-2);
      s += c.warped ? " w " + grid(secAt(c, c.off), 1e-2) + " " + grid(secAt(c, c.off + c.len), 1e-2) : " p " + grid(c.off, 1e-2);
      v.push_back(s + (c.mute ? " m" : "") + (c.loop ? " l" + grid(c.loopA, 1e-3) + " " + grid(c.loopB, 1e-3) : ""));
      continue;
    }
    const bool round = c.loop && c.loopB - c.loopA > 1e-3;
    double pos = c.off;
    for (double at = 0; at < c.len - 1e-6;) {  // a loop as the notes one hears
      const double end = round ? std::max(c.loopB, pos + 1e-3) : pos + c.len, len = std::min(end - pos, c.len - at);
      for (auto& n : c.notes) {
        if (n.s < pos - 1e-6 || n.s >= pos + len - 1e-6) continue;
        const double from = at + n.s - pos;
        v.push_back("n " + grid(c.start + from, 1e-3) + " " + grid(std::min(n.l, c.len - from), 1e-3) + " " + std::to_string(n.p) + " " + grid(n.v * 127, 1) + (n.mute || c.mute ? " m" : ""));
      }
      at += len;
      pos = round ? c.loopA : pos + len;
    }
  }
  std::sort(v.begin(), v.end());
  std::string s;
  for (auto& x : v) s += x + "\n";
  return s.empty() ? "" : shortSha(s);
}
std::string tempoText(const imports::Project& p) {
  auto num = [](double v) { return grid(v, 1e-2); };
  std::string s = num(p.bpm) + (p.tempo.empty() ? "" : p.tempoRamp0 ? "r" : "");
  for (auto& t : p.tempo) s += " " + grid(t.b, 1e-2) + ":" + num(t.bpm) + (t.ramp ? "r" : "");
  s += " " + std::to_string(p.sigN) + "/" + std::to_string(p.sigD);
  for (auto& g : p.sigs) s += " " + grid(g.b, 1e-2) + ":" + std::to_string(g.n) + "/" + std::to_string(g.d);
  return s;
}
std::string keyOf(const std::string& track, Role r) { return imports::infoText({track, r}).substr(8); }
}  // namespace

// ---------------------------------------------------------------- what a set says
// (a finished sound is longer or shorter with every Send: only that nobody cut or moved it counts)
static void as(Face& f, Role r) { f.role = r; if (r == Role::Sound && f.whole) f.clips = "whole"; }
Faces facesOf(const imports::Project& p) {
  Faces f;
  Face t;
  t.track = kSong;
  t.clips = tempoText(p);
  t.empty = false;
  f[kSong] = t;
  for (size_t i = 0; i < p.tracks.size(); ++i) {
    const imports::FTrack& x = p.tracks[i];
    if (x.kind == imports::FTrack::Return) continue;
    Face c;
    imports::Tag tag;
    c.id = x.id;
    c.at = (int)i;
    c.name = x.name;
    c.vol = x.vol; c.pan = x.pan; c.mute = x.mute;
    c.group = x.kind == imports::FTrack::Group;
    c.midi = x.kind == imports::FTrack::Midi;
    c.whole = x.clips.size() == 1 && !x.clips[0].midi && !x.clips[0].mute && x.clips[0].start < 1e-3 && std::fabs(x.clips[0].off) < 1e-3;
    c.clips = playsOf(x);
    c.empty = c.clips.empty();
    std::string key;
    if (imports::readInfo(x.info, tag) && partId(tag.track)) {
      key = keyOf(tag.track, tag.role);
      if (f.count(key)) key.clear();  // a copy of the track, made there: a new one
      else { c.track = tag.track; as(c, tag.role); }
    }
    if (key.empty()) key = "#" + x.id;
    for (int n = 2; f.count(key); ++n) key = "#" + x.id + " " + std::to_string(n);
    f[key] = std::move(c);
  }
  return f;
}
Value facesValue(const Faces& f) {
  fm::ObjBuilder o;
  for (auto& [k, x] : f) {
    std::vector<Value> v = {Value::str(x.track), Value::num((int)x.role), Value::str(x.id), Value::num(x.at), Value::str(x.name), Value::str(x.clips), Value::num(x.vol), Value::num(x.pan),
                            Value::num((x.mute ? 1 : 0) + (x.empty ? 2 : 0) + (x.group ? 4 : 0) + (x.midi ? 8 : 0) + (x.whole ? 16 : 0)), Value::str(x.wav)};
    o.set(fm::key(k), fm::makeArr(std::move(v)));
  }
  return o.build();
}
Faces readFaces(const Value& v) {
  Faces f;
  each(v, [&](const std::string& k, const Value& a) {
    if (a.size() < 10) return;
    Face x;
    x.track = text(a.at(0));
    x.role = (Role)std::clamp((int)a.at(1).num(), 0, 3);
    x.id = text(a.at(2)); x.at = (int)a.at(3).num(); x.name = text(a.at(4)); x.clips = text(a.at(5));
    x.vol = a.at(6).num(); x.pan = a.at(7).num();
    const int b = (int)a.at(8).num();
    x.mute = b & 1; x.empty = b & 2; x.group = b & 4; x.midi = b & 8; x.whole = b & 16;
    x.wav = text(a.at(9));
    f[k] = std::move(x);
  });
  return f;
}

namespace {
struct Clean { std::string dir; ~Clean() { std::error_code ec; if (!dir.empty()) fs::remove_all(u8(dir), ec); } };
// the project in it. A DAWproject without the sounds inside: only their names are looked at
bool projectOf(const std::string& path, imports::Project& p, std::string* sha, bool* ours, std::string& err) {
  std::string bytes;
  if (!frame::readFile(path, &bytes)) { err = "cannot be read"; return false; }
  if (sha) *sha = shaOf(bytes);
  if (imports::isAbletonSet(path)) {
    if (std::string xml; ours && imports::abletonXml(path, xml, err)) *ours = imports::asWeWroteIt(std::move(xml));
    return imports::readAbleton(path, p, err);
  }
  fm::zip::Reader z;
  std::string xml;
  if (!z.open(bytes, err, true) || !z.get("project.xml", (size_t)256 << 20, xml, err)) return false;
  bytes.clear();
  fm::zip::Writer w;
  if (!w.add("project.xml", xml, true)) { err = "cannot be read"; return false; }
  w.finish();
  std::error_code ec;
  Clean tmp{str(fs::temp_directory_path() / ("fortuan-set-" + newPersonId()))};
  fs::create_directories(u8(tmp.dir), ec);
  const std::string packed = tmp.dir + "/set.dawproject";
  if (!frame::writeFileAtomic(packed, w.bytes())) { err = "cannot be read"; return false; }
  const bool ok = imports::readDawproject(packed, p, err);
  if (!p.temp.empty()) fs::remove_all(u8(p.temp), ec);
  p.temp.clear();
  if (ours) *ours = p.app.rfind("Fortuan", 0) == 0;
  // its tracks have no number that lasts: their names do that work
  std::map<std::string, int> n;
  for (auto& t : p.tracks) { const int k = ++n[t.name]; t.id = "n " + t.name + (k > 1 ? " " + std::to_string(k) : ""); }
  return ok;
}
}  // namespace

bool readSet(const std::string& path, SetRead& out, std::string& err) {
  imports::Project p;
  if (!projectOf(path, p, &out.sha, &out.ours, err)) return false;
  out.program = p.app;
  out.faces = facesOf(p);
  for (auto& t : p.tracks) for (auto& c : t.clips) if (!c.midi) out.uses.insert(str(u8(!c.file.empty() ? c.file : c.fileName).filename()));
  const fs::path at = u8(path);
  std::error_code ec;
  for (auto& [k, f] : out.faces)
    if (k != kSong)
      if (const fs::path w = at.parent_path() / u8(str(at.stem()) + " " + files::exportFileName(f.name, "") + ".wav"); fs::is_regular_file(w, ec)) f.wav = str(w.filename());
  return true;
}

std::string Outside::name() const { return str(u8(file).stem()); }
std::vector<std::pair<std::string, std::string>> setsIn(const std::string& folder) {
  std::vector<std::pair<std::string, std::string>> v;
  static const std::set<std::string> kNot = {"fortuan", "sounds and notes", "backup", "samples", "ableton project info"};
  std::function<void(const fs::path&, const std::string&, int)> in = [&](const fs::path& d, const std::string& rel, int deep) {
    std::error_code ec;
    for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string n = str(it->path().filename());
      if (n.empty() || n[0] == '.') continue;
      std::error_code e2;
      if (it->is_directory(e2)) { if (deep < 3 && !it->is_symlink(e2) && !kNot.count(lower(n))) in(it->path(), rel + n + "/", deep + 1); }
      else if (const std::string l = lower(n); ends(l, ".als") || ends(l, ".dawproject"))
        if (const std::string t = tagOf(it->path()); !t.empty()) v.push_back({rel + n, t});
    }
  };
  in(u8(folder), "", 0);
  std::sort(v.begin(), v.end());
  return v;
}

std::vector<std::string> otherIn(const Face& a, const Face& b) {
  std::vector<std::string> w;
  if (a.clips != b.clips) w.push_back("notes");
  if (std::fabs(a.vol - b.vol) > 0.004 * std::max(0.1, std::max(a.vol, b.vol)) || std::fabs(a.pan - b.pan) > 0.008) w.push_back("mix");
  if (a.mute != b.mute) w.push_back("mute");
  if (a.name != b.name) w.push_back("name");
  return w;
}
size_t apart(const Faces& a, const Faces& b) {
  size_t n = 0;
  for (auto& [k, x] : a) { auto y = b.find(k); n += y == b.end() || !otherIn(x, y->second).empty(); }
  for (auto& [k, x] : b) n += !a.count(k);
  return n;
}

// ---------------------------------------------------------------- writing
bool Drop::ours(const std::string& rel) {
  auto k = known.find(rel);
  if (k == known.end()) return false;
  const std::string t = tagOf(u8(path(rel)));
  const size_t sp = k->second.find(' ');
  if (t.empty() || sp == std::string::npos) return false;
  if (k->second.compare(0, sp, t) == 0) return true;
  const std::string sha = k->second.substr(sp + 1);  // another time on it (a sync program, a copy): what is in it counts
  if (ai::sha256File(path(rel)) != sha) return false;
  k->second = t + " " + sha;
  return true;
}
std::string Drop::place(const std::string& rel) {
  std::error_code ec;
  const fs::path p = u8(rel);
  for (int i = 1; i < 10000; ++i) {
    const std::string r = i == 1 ? rel : str(p.parent_path() / u8(str(p.stem()) + " " + std::to_string(i) + str(p.extension())));
    if (!fs::exists(fs::symlink_status(u8(path(r)), ec)) || ours(r)) return r;
  }
  return "";
}
bool Drop::wrote(const std::string& rel) {
  const std::string t = tagOf(u8(path(rel))), sha = t.empty() ? "" : ai::sha256File(path(rel));
  if (sha.empty()) return false;
  known[rel] = t + " " + sha;
  return true;
}
bool Drop::put(std::string& rel, const std::string& bytes) {
  const std::string to = place(rel), sha = shaOf(bytes);
  if (to.empty()) return false;
  rel = to;
  if (ours(to) && ends(known[to], " " + sha)) return true;
  std::error_code ec;
  fs::create_directories(u8(path(to)).parent_path(), ec);
  if (!frame::writeFileAtomic(path(to), bytes)) return false;
  known[to] = tagOf(u8(path(to))) + " " + sha;
  return true;
}
void Drop::drop(const std::string& rel) {
  std::error_code ec;
  if (ours(rel)) fs::remove(u8(path(rel)), ec);
  known.erase(rel);
}

// ---------------------------------------------------------------- the app: at Send
void Together::setOthers(bool on) {
  if (!fT || fT->others == on) return;
  fT->others = on;
  fT->outKey.clear();
  store();
  refresh();
  if (on) look(true);
}
std::string Together::outKey() {
  std::string k = fT->s.myName + "\n" + fSong->name + "\n";
  for (auto& [id, c] : cuts().parts) k += id + c.pieceHash + c.extraHash + "\n";
  for (const std::string& id : cuts().order) k += id + " ";
  return shortSha(k);
}
std::vector<std::string> Together::returnsToRender() {
  return fT->others && outKey() != fT->outKey ? imports::returnsFor(*fSong) : std::vector<std::string>();
}

namespace {
struct WavJob { std::string track, sha, rel, key; imports::Level level; double secs = 0, rate = 48000; int channels = 2; bool ok = false; };
struct Copy { std::string from, rel; };
}  // namespace

// Everything somebody without Fortuan can use, then `then`. Nothing here holds a Send up: what cannot be written is said
void Together::writeOthers(std::function<void()> then) {
  const std::string key = fT->others ? outKey() : "";
  if (!fT->others || key == fT->outKey) { fReturns.clear(); return then(); }
  song::Song& S = *fSong;
  const std::string who = cloud::safeFileName(fT->s.myName.empty() ? "Me" : fT->s.myName), dir = "Sounds and Notes/" + who + "/", tempo = tempoKey(S.value());
  auto drop = std::make_shared<Drop>(fT->folder, fT->files);
  auto wavs = std::make_shared<std::vector<WavJob>>();
  auto bytes = std::make_shared<std::map<std::string, std::string>>();
  // each track has a name of its own there, for as long as it is called so: "03 Bass"
  std::map<std::string, std::string> bases, old = fT->bases;
  std::set<std::string> taken;
  for (auto& [id, b] : old) if (b.size() > 3) taken.insert(b.substr(0, 2));
  for (size_t i = 0; i < S.tracks.size(); ++i) {
    const song::Track& t = S.tracks[i];
    if (t.group) continue;
    const std::string name = files::exportFileName(t.name, "");
    std::string b;
    if (auto o = old.find(t.id); o != old.end()) b = o->second.size() > 3 && o->second.substr(3) == name ? o->second : o->second.substr(0, 3) + name;
    else {
      size_t n = i + 1;
      auto two = [](size_t n) { return (n < 10 ? "0" : "") + std::to_string(n % 100); };
      for (int k = 0; k < 99 && taken.count(two(n)); ++k) ++n;
      taken.insert(two(n));
      b = two(n) + " " + name;
    }
    bases[t.id] = b;
    WavJob w;
    w.track = t.id;
    w.rel = dir + b + ".wav";
    if (t.kind == "return") {
      auto r = fReturns.find(t.id);
      if (r == fReturns.end()) continue;
      w.sha = shaOf(r->second);
      (*bytes)[w.sha] = std::move(r->second);
    } else {
      const auto r = fT->s.recs.find(t.id);
      if (t.clips.empty() || r == fT->s.recs.end() || r->second.part.sound.empty() || r->second.part.tempo != tempo) continue;
      w.sha = r->second.part.sound;
      if (auto b = fOut.pieces.find(w.sha); b != fOut.pieces.end()) (*bytes)[w.sha] = b->second;  // the folder has it with the next step
      w.level = imports::levelOf(S, t.id);
    }
    w.key = shortSha(w.sha + w.level.key());
    wavs->push_back(std::move(w));
  }
  fReturns.clear();
  fRuns = true;
  run([this, w = fW, drop, wavs, bytes, bases, dir, key, then, made = fT->made]() mutable -> std::function<void()> {
    for (WavJob& j : *wavs) {
      files::WavInfo info;
      if (auto m = made.find(j.track); m != made.end() && m->second == j.key + j.rel && drop->ours(j.rel) && files::wavInfo(drop->path(j.rel), info)) {
        j.secs = info.secs; j.rate = info.rate; j.channels = info.channels;
        j.ok = true;
        continue;
      }
      std::string b, err;
      if (auto i = bytes->find(j.sha); i != bytes->end()) b = i->second;
      else w->share->get(j.sha, b);
      files::Pcm p;
      if (b.empty() || !files::readAudioBytes(b, p, err) || !p.frames()) continue;
      imports::applyLevel(j.level, p);
      float peak = 0;
      for (auto* c : {&p.L, &p.R}) for (float v : *c) peak = std::max(peak, std::fabs(v));
      files::WriteOpts o;
      o.dither = false;
      o.bits = peak > 1 ? 32 : 24;
      if (!files::encodeAudio(p, o, b, err) || !drop->put(j.rel, b)) continue;
      j.secs = (double)p.frames() / p.sr; j.rate = p.sr; j.channels = p.channels();
      j.ok = true;
      made[j.track] = j.key + j.rel;
    }
    return [this, w, drop, wavs, bases, dir, key, then, made]() mutable {
      if (w != fW || !fSong) { fRuns = false; return other(); }
      // what is written of the song itself
      song::Song& S = *fSong;
      imports::GoingOut how;
      rest::DawExtra extra;
      extra.beforeMaster = true;
      for (WavJob& j : *wavs) {
        const int i = S.trackIndex(j.track);
        if (!j.ok || i < 0) continue;
        how.sounds[j.track] = {drop->path(j.rel), j.secs};
        rest::DawStem st{i, drop->path(j.rel), j.secs, j.rate, j.channels};
        for (int g = S.trackIndex(S.tracks[(size_t)i].grp), n = 0; g >= 0 && n < 32 && S.tracks[(size_t)i].out != "master"; g = S.trackIndex(S.tracks[(size_t)g].grp), ++n) {
          st.vol *= S.tracks[(size_t)g].vol * S.vcaGain(S.tracks[(size_t)g]);
          st.mute |= S.tracks[(size_t)g].mute;
        }
        st.mute |= S.tracks[(size_t)i].mute;
        extra.stems.push_back(st);
      }
      auto copies = std::make_shared<std::vector<Copy>>();
      how.recording = [&](const std::string& buf) {
        const std::string from = S.wavPath(buf), rel = dir + "Recordings/" + imports::recordingName(S, buf);
        std::error_code ec;
        if (from.empty() || !fs::exists(u8(from), ec)) return std::string();
        if (std::none_of(copies->begin(), copies->end(), [&](const Copy& c) { return c.rel == rel; })) copies->push_back({from, rel});
        return drop->path(rel);
      };
      auto out = std::make_shared<imports::Unbuilt>(imports::unbuild(S, how));
      std::vector<std::pair<std::string, std::string>> texts;  // files with notes and words
      for (auto& t : S.tracks) {
        std::vector<std::string> ids;
        for (auto& c : t.clips) if (c.midi || c.buf.empty()) ids.push_back(c.id);
        if (!t.sound() || ids.empty()) continue;
        if (std::string m = pr::midiFile(S, ids); !m.empty()) texts.push_back({dir + bases[t.id] + ".mid", std::move(m)});
      }
      if (std::string m = pr::midiFile(S, {}); !m.empty()) texts.push_back({dir + "Song.mid", std::move(m)});
      {
        char b[120];
        std::string t = S.name + "\n\n";
        for (size_t i = 0; i < S.tempo.pts.size(); ++i) {
          const song::TempoPt& p = S.tempo.pts[i];
          std::snprintf(b, sizeof b, "Bar %d: %g BPM%s\n", S.sigs.pos(p.b).bar + 1, p.bpm, p.ramp && i + 1 < S.tempo.pts.size() ? ", glides to next" : "");
          t += b;
        }
        for (auto& g : S.sigs.list) { std::snprintf(b, sizeof b, "Bar %d: %d/%d\n", g.bar + 1, g.n, g.d); t += b; }
        texts.push_back({dir + "Tempo.txt", t});
      }
      const std::string base = cloud::safeFileName(S.name.empty() ? "Song" : S.name) + " from " + cloud::safeFileName(fT->s.myName.empty() ? "Me" : fT->s.myName);
      auto pack = std::make_shared<rest::DawPack>(rest::buildDawproject(S, nullptr, extra));
      std::set<std::string> uses;  // sounds that sets of others play stay
      for (auto& [f, o] : fT->sets) if (!o.ours) uses.insert(o.uses.begin(), o.uses.end());
      run([this, w, drop, out, copies, texts, base, pack, bases, dir, key, then, made, uses, wavs]() mutable -> std::function<void()> {
        std::error_code ec;
        bool ok = true;
        std::set<std::string> now;
        std::vector<std::string> wrote;
        std::vector<Faces> read;
        for (auto& j : *wavs) if (j.ok) now.insert(j.rel);
        for (auto& c : *copies) {
          now.insert(c.rel);
          if (fs::exists(u8(drop->path(c.rel)), ec)) continue;  // its name says which one it is: it never changes
          fs::create_directories(u8(drop->path(c.rel)).parent_path(), ec);
          const fs::path part = u8(drop->path(c.rel) + ".part");
          bool good = fs::copy_file(u8(c.from), part, fs::copy_options::overwrite_existing, ec) && !ec;
          if (good) { fs::rename(part, u8(drop->path(c.rel)), ec); good = !ec && drop->wrote(c.rel); }
          if (!good) fs::remove(part, ec);
          ok &= good;
        }
        for (auto& [rel, b] : texts) { std::string r = rel; ok &= drop->put(r, b); now.insert(r); }
        auto after = [&](const std::string& rel) {  // how it looks to whoever reads it, for comparing later
          now.insert(rel);
          SetRead s;
          std::string err;
          if (!readSet(drop->path(rel), s, err)) return;
          wrote.push_back(s.sha);
          read.push_back(std::move(s.faces));
        };
        imports::AlsNotes notes;
        std::string set = base + ".als";
        if (const std::string b = imports::abletonFile(out->project, drop->path(""), &notes); !b.empty() && drop->put(set, b)) after(set); else ok = false;
        for (auto& n : notes.left) out->left.push_back("No sound file: " + n);
        const std::string daw = drop->place(base + ".dawproject");
        std::string err;
        if (!daw.empty() && rest::packDawproject(*pack, drop->path(daw), err) && drop->wrote(daw)) after(daw); else ok = false;
        // names that are not used any more
        std::vector<std::string> gone;
        for (auto& [rel, k] : drop->known)
          if (rel.rfind(dir, 0) == 0 && rel.find('/', dir.size()) == std::string::npos && !now.count(rel) && !uses.count(rel.substr(dir.size()))) gone.push_back(rel);
        for (auto& r : gone) drop->drop(r);
        return [this, w, drop, out, ok, wrote, read = std::move(read), bases, key, then, made]() mutable {
          fRuns = false;
          if (w != fW) return other();
          fT->files = std::move(drop->known);
          fT->bases = bases;
          fT->made = made;
          for (auto& s : wrote) if (std::find(fT->wrote.begin(), fT->wrote.end(), s) == fT->wrote.end()) fT->wrote.push_back(s);
          if (fT->wrote.size() > 40) fT->wrote.erase(fT->wrote.begin(), fT->wrote.end() - 40);
          for (auto& f : read) remember(std::move(f));
          if (ok) fT->outKey = key;
          else fA.fUi.notify("Not all files for other programs can be written", 2);
          fOutLeft = out->left;
          for (auto& n : rest::liveNote()) fOutLeft.push_back(n);
          store();
          then();
        };
      });
    };
  });
}

// ---------------------------------------------------------------- what lies in the folder
void Together::remember(Faces f) {  // a set as it left a Fortuan: what a friend started from
  auto& B = fT->froms;
  B.erase(std::remove_if(B.begin(), B.end(), [&](const Faces& b) { return !apart(b, f); }), B.end());
  B.push_back(std::move(f));
  if (B.size() > 12) B.erase(B.begin());
}
std::function<Together::SetsCame()> Together::looksForSets() const {
  if (!fT->others) return nullptr;
  std::map<std::string, std::string> tags;
  for (auto& [f, o] : fT->sets) tags[f] = o.tag;
  return [folder = fT->folder, tags, bad = fBadSets] {
    SetsCame r;
    r.looked = true;
    for (auto& [file, tag] : setsIn(folder)) {
      r.there.insert(file);
      if (auto t = tags.find(file); t != tags.end() && t->second == tag) continue;
      if (auto t = bad.find(file); t != bad.end() && t->second == tag) continue;
      SetRead s;
      std::string err;
      const bool ok = readSet(folder + "/" + file, s, err);
      r.came.push_back({file, tag, ok, std::move(s)});
    }
    return r;
  };
}
void Together::setsCame(SetsCame r) {
  if (!r.looked || !fT->others) return;
  bool other = false;
  std::set<std::string> wrote(fT->wrote.begin(), fT->wrote.end());
  for (auto& [id, p] : fT->s.people) wrote.insert(p.wrote.begin(), p.wrote.end());
  for (auto it = fT->sets.begin(); it != fT->sets.end();)
    if (!r.there.count(it->first)) { it = fT->sets.erase(it); other = true; } else ++it;
  for (auto& c : r.came) {
    if (!c.ok) { fBadSets[c.file] = c.tag; continue; }  // half there: looked at again when it is another one
    other = true;
    Outside& o = fT->sets[c.file];
    o.file = c.file;
    o.tag = c.tag;
    o.ours = c.read.ours || wrote.count(c.read.sha);
    if (o.ours) { remember(c.read.faces); o.now = o.seen = {}; o.uses.clear(); continue; }
    o.now = std::move(c.read.faces);
    if (const Faces* b = basis(o); b && b != &o.seen) o.seen = Faces(*b);
    o.uses = std::move(c.read.uses);
  }
  if (other) store();
}

// the set it was made from: the one it differs least from
const Faces* Together::basis(const Outside& o) const {
  const Faces* from = o.seen.empty() ? nullptr : &o.seen;
  size_t least = from ? apart(o.now, *from) : 0;
  for (const Faces& b : fT->froms) if (const size_t n = apart(o.now, b); !from || n < least) { from = &b; least = n; }
  return from;
}

std::vector<Together::SetRow> Together::sets() const {
  std::vector<SetRow> v;
  if (fT && fT->others) for (auto& [f, o] : fT->sets) if (!o.ours) v.push_back({f, setName(o), o.who});
  return v;
}
std::string Together::setName(const Outside& o) const { return (ends(lower(o.file), ".als") ? "Live Set “" : "DAWproject “") + o.name() + "”"; }
void Together::nameSet(const std::string& file, const std::string& who) {
  if (!fT) return;
  auto o = fT->sets.find(file);
  if (o == fT->sets.end()) return;
  o->second.who = who.substr(0, 60);
  store();
  refresh();
}
void Together::openSet(const std::string& file) { if (fT) rest::openOtherApp(fA, fT->folder + "/" + file); }

// ---------------------------------------------------------------- offers
namespace {
// which track of the song each one is. Live keeps the info text: then a track without one is new. When no track has one, the
// set was made by hand or by a program that drops it: the number it had when it left, then its name
void linkUp(Faces& f, const Faces* from, const song::Song& s) {
  if (std::any_of(f.begin(), f.end(), [](auto& x) { return x.first != kSong && !x.second.track.empty(); })) return;
  auto track = [&](const std::string& name) { for (auto& t : s.tracks) if (t.name == name) return t.id; return std::string(); };
  std::set<std::string> names;
  for (auto& [k, x] : f) names.insert(x.name);
  for (auto& [k, x] : f) {
    if (k == kSong) continue;
    if (from) for (auto& [bk, b] : *from) if (bk != kSong && !b.track.empty() && b.id == x.id && b.name == x.name && b.midi == x.midi) { x.track = b.track; as(x, b.role); }
    if (!x.track.empty()) continue;
    for (auto& [end, role] : {std::pair<const char*, Role>{" notes", Role::Notes}, {" dry", Role::Dry}, {" (sound)", Role::Sound}})
      if (x.track.empty() && ends(x.name, end))
        if (const std::string id = track(x.name.substr(0, x.name.size() - std::string(end).size())); !id.empty()) { x.track = id; as(x, role); x.name = x.name.substr(0, x.name.size() - std::string(end).size()); }
    if (!x.track.empty()) continue;
    x.track = track(x.name);
    if (!x.track.empty() && (names.count(x.name + " notes") || names.count(x.name + " dry"))) as(x, Role::Sound);
  }
}
std::string freshId(const std::string& set, const std::string& key) { return "x" + shaOf(set + "\n" + key).substr(0, 9); }
}  // namespace

const Faces& Together::songFaces() {
  if (!fFacesOf.sameNode(fSong->value())) {
    imports::GoingOut how;
    how.recording = [this](const std::string& buf) { return "/" + imports::recordingName(*fSong, buf); };
    const imports::Unbuilt u = imports::unbuild(*fSong, how);
    fFaces = facesOf(u.project);
    fFacesOf = fSong->value();
  }
  return fFaces;
}

void Together::readSets() {  // after readOffers: what the sets offer goes behind what people do
  if (!fT->others || fT->newer) return;
  for (auto& [file, o] : fT->sets) {
    if (o.ours || o.now.empty()) continue;
    Faces now = o.now, from = basis(o) ? *basis(o) : Faces();
    linkUp(from, nullptr, *fSong);
    linkUp(now, &from, *fSong);
    std::map<std::string, Offer> got;  // by part
    auto offer = [&](const std::string& part, const std::string& key) -> Offer& {
      Offer& x = got[part];
      x.part = part;
      x.set = file;
      if (std::find(x.keys.begin(), x.keys.end(), key) == x.keys.end()) {
        const Face& f = now.at(key);
        x.keys.push_back(key);
        x.mark += key + f.clips + grid(f.vol, 1e-2) + " " + grid(f.pan, 1e-2) + (f.mute ? "m" : "") + f.name;
      }
      return x;
    };
    auto say = [](Offer& x, const std::string& w) { if (x.say.find(w) == std::string::npos) x.say += (x.say.empty() ? "" : ", ") + w; };
    for (auto& [key, x] : now) {
      const auto b = from.find(key);
      const Face* was = b != from.end() ? &b->second : nullptr;
      if (was && otherIn(x, *was).empty()) continue;
      const Face* here = nullptr;
      const int i = key == kSong ? 0 : x.track.empty() ? -1 : fSong->trackIndex(x.track);
      Face own;  // the track as it is here now
      if (i >= 0 && key != kSong) {
        const song::Track& t = fSong->tracks[(size_t)i];
        own = x;
        own.name = t.name; own.vol = t.vol; own.pan = t.panMid(); own.mute = t.mute;
        if (x.role != Role::Sound)
          for (const Role r : {x.role, Role::Notes, Role::Dry, Role::Whole}) if (auto f = songFaces().find(keyOf(x.track, r)); f != songFaces().end()) { own.clips = f->second.clips; break; }
        here = &own;
      } else if (key == kSong) here = &songFaces().at(kSong);
      if (key == kSong) {
        if (here && here->clips == x.clips) continue;
        if (!fLocked.count(kSong)) say(offer(kSong, key), "tempo");
        continue;
      }
      if (i < 0) {  // not in the song: it was made there, or its track is gone here
        const std::string id = freshId(file, key);
        if (x.group || x.empty || fSong->trackIndex(id) >= 0 || (was && was->clips == x.clips)) continue;
        Offer& n = offer(id, key);
        n.fresh = true;
        n.name = x.name;
        n.say = "new";
        if (!x.wav.empty()) n.wav = str(u8(file).parent_path() / u8(x.wav));
        continue;
      }
      const song::Track& t = fSong->tracks[(size_t)i];
      std::vector<std::string> what;
      Face old = was ? *was : *here;
      if (!was && x.role == Role::Sound) { old.vol = 1; old.pan = 0; }  // its level is in the sound
      for (const std::string& w : otherIn(x, old)) {
        if ((x.role == Role::Notes || x.role == Role::Dry) && w != "notes") continue;  // the finished sound's track has these
        if (w == "notes" && x.role == Role::Sound) continue;
        if (w == "notes" && here->clips == x.clips) continue;
        if (Face m = *here; w == "mix" && x.role == Role::Whole) { m.clips = x.clips; m.name = x.name; m.mute = x.mute; if (otherIn(x, m).empty()) continue; }
        if (w == "mute" && t.mute == x.mute) continue;
        if (w == "name" && t.name == x.name) continue;
        what.push_back(w);
      }
      if (!what.empty() && !fLocked.count(t.id)) {
        Offer& n = offer(t.id, key);
        for (auto& w : what) say(n, w == "notes" && x.role != Role::Notes && !t.hasNotes() ? "clips" : w);
        if (!x.wav.empty()) n.wav = str(u8(file).parent_path() / u8(x.wav));
      }
      if (x.role == Role::Sound && was && was->clips != x.clips && !x.empty) {  // its finished sound was cut up there: that is a track of its own here
        const std::string id = freshId(file, key + " clips " + x.clips);
        if (fSong->trackIndex(id) < 0) {
          Offer& n = offer(id, key);
          n.fresh = true;
          n.name = x.name + " (" + o.name() + ")";
          n.say = "new, from its sound";
        }
      }
    }
    for (auto& [part, x] : got) fOffers.push_back(std::move(x));
  }
}

void Together::accept(const Offer& o) {
  auto s = fT->sets.find(o.set);
  if (s == fT->sets.end()) return;
  if (const Faces* b = basis(s->second); b && b != &s->second.seen) s->second.seen = Faces(*b);
  for (const std::string& k : o.keys) if (auto n = s->second.now.find(k); n != s->second.now.end()) s->second.seen[k] = n->second;
}
void Together::leaveSet(const Offer& o) {
  // two offers of one track (its mix, and its sound cut up) are answered together
  accept(o);
  store();
  refresh();
}

namespace {
bool closeTo(const Value& a, const Value& b, double def = 0, double tol = 2e-3) { return std::fabs((a.isNum() ? a.num() : def) - (b.isNum() ? b.num() : def)) < tol; }
bool isMidi(const Value& c) { return !c.get("buf").isStr(); }
bool isOn(const Value& v) { return v.isBool() ? v.boolean() : v.isNum() && v.num() != 0; }
// a clip that came from a set, with what the song's own clip at that place knows more (glides, chance, edits, envelopes)
Value merged(const Value& mine, Value c) {
  auto set = [&](Value v, const char* k, const Value& from) { return from.isNull() ? v.find(fm::key(k)) ? fm::objWithout(v, fm::key(k)) : v : fm::objWith(v, fm::key(k), from); };
  if (isMidi(c)) {
    const auto old = song::Song::notesFrom(mine.get("notes"));
    auto ns = song::Song::notesFrom(c.get("notes"));
    size_t same = 0;
    const double shift = (mine.get("off").isNum() ? mine.get("off").num() : 0) - (c.get("off").isNum() ? c.get("off").num() : 0);
    for (auto& n : ns) {
      n.s += shift;
      for (auto& q : old)
        if (std::fabs(q.s - n.s) < 2e-3 && std::fabs(q.l - n.l) < 2e-3 && q.p == n.p && std::fabs(q.v - n.v) < 0.005 && q.m == n.m) { n = q; ++same; break; }
        else if (std::fabs(q.s - n.s) < 2e-3 && q.p == n.p) { n.raw = q.raw; }  // only its length, velocity or mute
    }
    const double off = mine.get("off").isNum() ? mine.get("off").num() : 0, end = off + mine.get("len").num();
    const size_t heard = (size_t)std::count_if(old.begin(), old.end(), [&](auto& q) { return q.s + q.l > off + 1e-6 && q.s < end - 1e-6; });
    Value r = mine;
    if (same != ns.size() || ns.size() != heard) r = fm::objWith(r, fm::key("notes"), song::Song::notesValue(ns));
    return isOn(mine.get("mute")) == isOn(c.get("mute")) ? r : set(r, "mute", c.get("mute"));
  }
  if (text(mine.get("buf")) != text(c.get("buf"))) return c;
  Value r = mine;
  for (const char* k : {"off", "gain", "fi", "fo"}) if (!closeTo(mine.get(k), c.get(k), 0, 1e-2)) r = set(r, k, c.get(k));
  if (isOn(mine.get("mute")) != isOn(c.get("mute"))) r = set(r, "mute", c.get("mute"));
  return r;
}
std::vector<Value> clipsOf(const Value& t) {
  std::vector<Value> v;
  for (size_t i = 0; i < t.get("clips").size(); ++i) v.push_back(t.get("clips").at(i));
  return v;
}
}  // namespace

void Together::takeSet(const Offer& o) {
  if (quiet()) return fA.fUi.notify("Stop recording or Live first", 2);
  if (fSong->liveOn) return fA.fUi.notify("Leave Live page first", 2);
  if (fRuns || fSetTaking) return;
  const auto s = fT->sets.find(o.set);
  if (s == fT->sets.end()) return;
  stopListening();
  fSetTaking = true;
  ++fExtra;
  std::map<std::string, Face> faces;
  Faces now = s->second.now, from = basis(s->second) ? *basis(s->second) : Faces();
  linkUp(from, nullptr, *fSong);
  linkUp(now, &from, *fSong);
  for (auto& k : o.keys) if (auto n = now.find(k); n != now.end()) faces[k] = n->second;
  run([this, w = fW, o, faces, path = fT->folder + "/" + o.set, tag = s->second.tag]() -> std::function<void()> {
    std::string err, file;
    imports::Project p;
    imports::Report rep;
    Value tempo;
    std::map<int, std::vector<std::pair<double, std::string>>> tokens;  // which recording each clip plays
    bool same = tagOf(u8(path)) == tag && projectOf(path, p, nullptr, nullptr, err);
    if (same && o.part == kSong) {
      imports::Project q;
      q.bpm = p.bpm; q.tempo = p.tempo; q.tempoRamp0 = p.tempoRamp0; q.sigN = p.sigN; q.sigD = p.sigD; q.sigs = p.sigs;
      q.tracks.emplace_back();  // (a song has at least one)
      imports::Built b;
      if (imports::build(q, b, err)) tempo = b.song;
    } else if (same) {
      for (auto& [k, f] : faces) if (f.at >= 0 && f.at < (int)p.tracks.size()) for (auto& c : p.tracks[(size_t)f.at].clips) if (!c.midi) tokens[f.at].push_back({c.start, soundToken(c)});
      file = imports::toSongFile(path, err, &rep);
    }
    return [this, w, o, faces, err, file, rep, tempo, tokens, same] {
      --fExtra;
      fSetTaking = false;
      if (w != fW || !fSong) return;
      if (!same) { fA.fUi.notify(setName(fT->sets[o.set]) + " was just saved again. Looking", 0); return look(true); }
      if (file.empty() && tempo.isNull()) return fA.fUi.notify(setName(fT->sets[o.set]) + " " + err, 3);
      if (layInSet(o, faces, file, tempo, tokens)) {
        if (rep.soundsMissing) fA.fUi.notify("Sounds are missing. In Live: Collect All and Save", 2);
      }
    };
  });
  changed();
}

bool Together::layInSet(const Offer& o, const std::map<std::string, Face>& faces, const std::string& file, const Value& tempo,
                        const std::map<int, std::vector<std::pair<double, std::string>>>& tokens) {
  song::Song& S = *fSong;
  if (fA.fDevices) fA.fDevices->flush();
  const auto set = fT->sets.find(o.set);
  if (set == fT->sets.end()) return false;
  const std::string who = set->second.who.empty() ? setName(set->second) : set->second.who;
  if (fLocked.count(o.part)) { fA.fUi.notify(refusal(o.part), 2); return false; }
  if (!fA.keepVersion("before", "Before changes from " + who)) { fA.fUi.notify("Time Machine can't be written, so nothing was taken in", 3); return false; }
  const std::string label = "Take from " + who, name = o.name.empty() ? partName(o.part) : o.name;
  std::string err;
  bool ok = false;
  if (o.part == kSong) {
    fm::Tx t = S.store().begin(label);
    for (const char* k : {"bpm", "tempo", "tempoRamp0", "sigN", "sigD", "sigs"}) {
      Value v = tempo.get(k);
      if (v.isNull()) v = std::string(k) == "sigN" || std::string(k) == "sigD" ? Value::num(4) : std::string(k) == "tempoRamp0" ? Value::boolean(false) : fm::emptyArr();
      if (std::string(k) == "bpm" && !v.isNum()) continue;
      t.set({fm::Seg::key(fm::key(k))}, v);
    }
    ok = t.commit();
  } else {
    const bool plays = o.say.find("notes") != std::string::npos || o.say.find("clips") != std::string::npos;
    std::map<int, Value> came;  // by place in the set
    for (auto& [k, f] : faces) {
      if (f.at < 0 || (!o.fresh && (f.role == Role::Sound || !plays))) continue;  // of a finished sound only the mixer counts
      std::vector<Value> t = trackpresets::loadSongTracks(S, file, {imports::trackId(f.at)}, fA.host().settingsDir(), err);
      if (t.empty()) { fA.fUi.notify(name + " can't be taken in: " + err, 3); return false; }
      // recordings the song has already are not taken twice
      std::vector<Value> clips = clipsOf(t[0]);
      if (auto T = tokens.find(f.at); T != tokens.end())
        for (Value& c : clips) {
          if (isMidi(c)) continue;
          for (auto& [start, tok] : T->second) if (std::fabs(start - c.get("start").num()) < 2e-3 && S.audio.count(tok)) { c = fm::objWith(c, fm::key("buf"), Value::str(tok)); break; }
        }
      came[f.at] = fm::objWith(t[0], fm::key("clips"), fm::makeArr(std::move(clips)));
    }
    if (o.fresh) {
      if (came.empty()) return false;
      Value t = came.begin()->second;
      t = trackpresets::reId(t, {{text(t.get("id")), o.part}});
      t = fm::objWith(fm::objWithout(t, fm::key("grp")), fm::key("name"), Value::str(o.name));
      fm::Tx tx = S.store().begin(label);
      const Value T = tx.root().get("tracks");
      std::vector<Value> all;
      for (size_t i = 0; i < T.size(); ++i) all.push_back(T.at(i));
      size_t at = all.size();
      while (at > 0 && text(all[at - 1].get("kind")) == "return") --at;
      all.insert(all.begin() + (long)at, t);
      tx.set({fm::Seg::key(fm::key("tracks"))}, fm::makeArr(std::move(all)));
      ok = tx.commit();
    } else {
      const int i = S.trackIndex(o.part);
      if (i < 0) return false;
      const std::vector<std::string> words = [&] { std::vector<std::string> v; for (const char* w : {"notes", "clips", "mix", "mute", "name"}) if (o.say.find(w) != std::string::npos) v.push_back(w); return v; }();
      auto has = [&](const char* w) { return std::find(words.begin(), words.end(), w) != words.end(); };
      const Faces seen = basis(set->second) ? *basis(set->second) : Faces();
      ok = S.editTrack(i, label.c_str(), [&](Value& t) {
        for (auto& [k, f] : faces) {
          if (f.role == Role::Whole || f.role == Role::Sound) {
            if (has("mix")) {
              double vol = f.vol, pan = f.pan;
              if (f.role == Role::Sound) {  // our level is in that sound already: what was done there comes on top
                auto was = seen.find(k);
                const double v0 = was != seen.end() && was->second.vol > 1e-6 ? was->second.vol : 1, p0 = was != seen.end() ? was->second.pan : 0;
                vol = S.tracks[(size_t)i].vol * f.vol / v0;
                pan = S.tracks[(size_t)i].pan + f.pan - p0;
              }
              t = fm::objWith(fm::objWith(t, fm::key("vol"), Value::num(std::clamp(vol, 0.0, 2.0))), fm::key("pan"), Value::num(std::clamp(pan, -1.0, 1.0)));
            }
            if (has("mute")) t = fm::objWith(t, fm::key("mute"), Value::boolean(f.mute));
            if (has("name")) t = fm::objWith(t, fm::key("name"), Value::str(f.name));
          }
          const auto c = came.find(f.at);
          if (c == came.end() || !(has("notes") || has("clips"))) continue;
          std::vector<Value> old = clipsOf(t), keep;
          std::vector<bool> used(old.size(), false);
          for (size_t q = 0; q < old.size(); ++q)
            if ((f.role == Role::Notes && !isMidi(old[q])) || (f.role == Role::Dry && isMidi(old[q]))) { keep.push_back(old[q]); used[q] = true; }
          for (Value& n : clipsOf(c->second)) {
            Value put = n;
            for (size_t q = 0; q < old.size(); ++q)
              if (!used[q] && isMidi(old[q]) == isMidi(n) && closeTo(old[q].get("start"), n.get("start")) && closeTo(old[q].get("len"), n.get("len"))) { put = merged(old[q], n); used[q] = true; break; }
            keep.push_back(put);
          }
          std::stable_sort(keep.begin(), keep.end(), [](const Value& a, const Value& b) { return a.get("start").num() < b.get("start").num(); });
          t = fm::objWith(t, fm::key("clips"), fm::makeArr(std::move(keep)));
        }
        return true;
      });
    }
  }
  if (!ok) { fA.fUi.notify(name + " can't be taken in", 3); return false; }
  accept(o);
  store();
  fA.fArr->edited(true);
  fA.fUi.notify("New from " + who + ": " + name, 1);
  refresh();
  return true;
}

// a file somebody exported beside the set: "Mix 3 Bass.wav"
void Together::listenWav(const Offer& o) {
  const std::string from = fT->folder + "/" + o.wav, dir = fSong->audioDir();
  if (dir.empty()) return;
  ++fExtra;
  run([this, w = fW, o, from, dir]() -> std::function<void()> {
    files::Pcm p;
    std::string err;
    std::error_code ec;
    fs::create_directories(u8(dir), ec);
    const std::string to = dir + "/fin_" + shortSha(from + tagOf(u8(from))) + ".wav";
    const bool ok = files::readAudio(from, p, err) && p.frames() && song::writeSound(to, p.L, p.R.empty() ? p.L : p.R, (int)std::lround(p.sr));
    return [this, w, o, to, ok, secs = (double)p.frames() / p.sr] {
      --fExtra;
      if (w != fW || !listens(o)) return;
      if (!ok || quiet()) return stopListening();
      song::Song::Listen l;
      l.track = o.part;
      l.sound = {to, secs, nullptr};
      l.vol = 1;  // Live put its level in
      l.pan = 0;
      fSong->listenTo = l;
      fA.fArr->sendAgain();
      if (!fA.fArr->playing()) fA.fArr->play(fA.fArr->cursor());
      fListenPlays = true;
      changed();
    };
  });
}

}  // namespace fn::together
