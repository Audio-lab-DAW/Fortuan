// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: projects of other programs. The test writes a small Ableton Live Set of its own (the way Live 12 writes
// one: gzip of XML) with a recording beside it, opens it and looks at every part of the song that comes out.
//   fortuan_native_imports_test --out DIR          (exit 0 = every check passed)
//   fortuan_native_imports_test --sets DIR [--save DIR]   reads every project under DIR and says what it found (a tool:
//                                                  --save writes each as a .421)
#include <algorithm>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "devices/catalog.h"
#include "devices/song_link.h"
#include "imports/als_read.h"
#include "imports/bitwig_read.h"
#include "imports/build.h"
#include "imports/flp_read.h"
#include "imports/rpp_read.h"
#include "imports/s1_read.h"
#include "imports/translate.h"
#include "json.h"
#include "song/engine.h"
#include "song/song.h"
#include "../../dsp/al_fade.h"
#include "../../dsp/al_mix.h"
#include "tests/als_fixture.h"
#include "zip.h"

namespace fs = std::filesystem;
using namespace fn;
using fm::Value;

namespace {
int gFails = 0, gChecks = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
bool nearly(double a, double b, double eps = 1e-3) { return std::fabs(a - b) <= eps; }

using alsfix::writeGzip;

const Value* at(const Value& v, const char* k) { return v.isObj() ? v.find(std::string_view(k)) : nullptr; }
double num(const Value& v, const char* k, double d = 0) { const Value* x = at(v, k); return x && x->isNum() ? x->num() : d; }
std::string str(const Value& v, const char* k) { const Value* x = at(v, k); return x && x->isStr() ? std::string(x->str()) : ""; }
size_t count(const Value& v, const char* k) { const Value* x = at(v, k); return x && x->isArr() ? x->size() : 0; }

imports::Project previousProject() {
  imports::Project p;
  p.bpm = 90;
  p.panLaw = 3;
  p.tracks.resize(1);
  p.tracks[0].name = "Old track";
  p.markers.push_back({1, "Old marker"});
  p.masterDevices.resize(1);
  p.masterDevices[0].name = "Old device";
  return p;
}

int ownSet(const fs::path& out) {
  const fs::path dir = out / "Test Project";
  const std::string file = alsfix::project(dir);

  check(imports::isForeign(file) && imports::foreignApp(file) == "Ableton Live", "an .als is a project of Ableton Live");
  check(!imports::isForeign((dir / "song.421").string()), "a .421 is not");

  imports::Project p;
  std::string err;
  check(imports::readForeign(file, p, err), "the set reads" + (err.empty() ? "" : ": " + err));
  check(p.app == "Ableton Live 12.2.7", "it says which Live wrote it");
  check(p.tracks.size() == 4, "four tracks: " + std::to_string(p.tracks.size()));
  if (p.tracks.size() != 4) return 1;
  check(p.tracks[0].kind == imports::FTrack::Midi && p.tracks[0].name == "Keys" && nearly(p.tracks[0].vol, 0.5) && nearly(p.tracks[0].pan, -0.25), "the MIDI track with its level and pan");
  check(p.tracks[2].parent == 1 && p.tracks[1].kind == imports::FTrack::Group, "the recording's track sits in the group");
  check(p.tracks[3].kind == imports::FTrack::Return, "the return comes last");
  check(p.tracks[0].sends.size() == 1 && nearly(p.tracks[0].sends[0], 0.5) && p.tracks[2].sends[0] == 0, "sends: half open, and Live's lowest value is closed");
  check(p.tracks[0].clips.size() == 1 && p.tracks[0].clips[0].notes.size() == 4, "the clip's four notes");
  check(p.tracks[0].devices.size() == 3 && p.tracks[0].devices[0].kind == "ableton:Eq8", "three devices, EQ Eight first");
  check(nearly(p.tracks[0].devices[0].value("Bands.0/ParameterA/Freq", 0), 1000), "a device's numbers under the file's names");
  check(p.tracks[2].clips.size() == 2 && !p.tracks[2].clips[0].file.empty() && p.tracks[2].clips[1].file.empty(), "one recording found beside the set, one not there");
  check(nearly(p.bpm, 120) && p.tempo.size() == 2 && nearly(p.tempo.back().bpm, 100), "tempo 120, then 100");
  check(p.sigs.size() == 1 && p.sigs[0].n == 3 && p.sigs[0].d == 4 && nearly(p.sigs[0].b, 32), "3/4 from beat 32");
  check(p.markers.size() == 2 && p.markers[0].name == "Intro" && p.markers[1].name == "Verse", "locators in order");

  imports::Project q;
  check(imports::readForeign(file, q, err, false) && q.tracks.size() == 4 && q.tracks[0].clips[0].notes.empty(), "the quick read lists the tracks without their notes");

  imports::Report rep;
  auto s = imports::openForeign(file, rep, err);
  check(s != nullptr, "the set opens as a song" + (err.empty() ? "" : ": " + err));
  if (!s) return 1;
  const Value& v = s->value();
  {
    std::string js;
    fm::json::write(js, v);
    std::ofstream(out / "song.json", std::ios::binary) << js;
  }
  check(nearly(num(v, "bpm"), 120), "song tempo");
  const Value* T = at(v, "tracks");
  check(T && T->size() == 4, "four tracks in the song");
  if (!T || T->size() != 4) return 1;
  const Value& keys = T->at(0);
  const Value& band = T->at(1);
  const Value& tone = T->at(2);
  const Value& ret = T->at(3);
  check(str(keys, "kind") == "inst" && str(band, "kind") == "group" && str(tone, "kind") == "audio" && str(ret, "kind") == "return", "their kinds");
  check(str(tone, "grp") == str(band, "id") && !str(band, "id").empty(), "the group holds the recording's track");
  check(nearly(num(keys, "vol"), 0.5) && nearly(num(keys, "pan"), -0.25) && nearly(num(tone, "pan"), 0.5), "levels and pans");
  {
    const Value* sd = at(keys, "sends");
    const Value* g = sd && sd->isObj() ? sd->find(str(ret, "id")) : nullptr;
    check(g && g->isNum() && nearly(g->num(), 0.5), "the send goes to the return");
  }
  // the looped clip: 8 beats of a 4 beat loop = two rounds
  {
    const Value* C = at(keys, "clips");
    check(C && C->size() == 2, "the looped clip is two rounds: " + std::to_string(C ? C->size() : 0));
    if (C && C->size() == 2) {
      check(nearly(num(C->at(0), "start"), 4) && nearly(num(C->at(0), "len"), 4) && nearly(num(C->at(1), "start"), 8), "at beats 4 and 8");
      check(count(C->at(0), "notes") == 4 && count(C->at(1), "notes") == 4, "each with its four notes");
      const Value* n = at(C->at(0), "notes");
      if (n && n->size() == 4) check(at(n->at(3), "m") && !at(n->at(0), "m"), "the note switched off in Live is muted here");
      if (n && n->size()) check(nearly(num(n->at(0), "p"), 60) && nearly(num(n->at(0), "l"), 1) && nearly(num(n->at(0), "v"), 100.0 / 127, 0.01), "a note's key, length and velocity");
    }
  }
  // devices
  {
    const Value* fx = at(keys, "fx");
    check(fx && fx->size() == 2, "two effects (the third has no counterpart): " + std::to_string(fx ? fx->size() : 0));
    if (fx && fx->size() == 2) {
      check(str(fx->at(0), "type") == "eq" && str(fx->at(1), "type") == "comp", "Pro EQ and Compressor");
      const Value* pp = at(fx->at(0), "p");
      const Value* bands = pp ? at(*pp, "bands") : nullptr;
      bool bell = false;
      if (bands && bands->isArr())
        for (size_t i = 0; i < bands->size(); ++i)
          if (nearly(num(bands->at(i), "f"), 1000, 0.5) && nearly(num(bands->at(i), "g"), 6, 0.01) && nearly(num(bands->at(i), "q"), 2, 0.01)) bell = true;
      check(bell, "the EQ's bell: 1 kHz, +6 dB, Q 2");
      const Value* cp = at(fx->at(1), "p");
      std::string js;
      if (cp) fm::json::write(js, *cp);
      std::printf("     compressor: %s\n", js.c_str());
    }
    check(rep.left.count("Corpus") == 1, "the report names the device left out");
    check(rep.close.count("EQ Eight") + rep.same.count("EQ Eight") == 1, "and the ones that came along");
  }
  // the recording
  {
    const Value* C = at(tone, "clips");
    check(C && C->size() == 1, "the found recording is a clip, the missing one is not: " + std::to_string(C ? C->size() : 0));
    if (C && C->size() == 1) {
      const Value& c = C->at(0);
      check(nearly(num(c, "start"), 8) && nearly(num(c, "len"), 3) && nearly(num(c, "off"), 1), "its place, length and start inside");
      check(nearly(num(c, "gain"), -6.02, 0.05), "its gain in dB");
      check(nearly(num(c, "fi"), 0.5), "its fade in");
      const Value* w = at(c, "warp");
      check(w && w->isObj() && str(*w, "mode") == "cx", "warped, Complex");
      const auto pts = song::Song::warpPts(w ? *w : Value());
      check(pts.size() >= 2 && nearly(pts.back().b - pts.front().b, 4 * (pts.back().s - pts.front().s), 0.01), "the warp markers: one second of sound over four beats");
    }
    check(rep.soundsMissing == 1 && rep.missing.size() == 1 && rep.missing[0] == "gone.wav", "the report names the missing sound");
  }
  // automation, tempo, the rest
  {
    const Value* pa = at(v, "pauto");
    const std::string pid = "t:" + str(keys, "id") + ":vol";
    const Value* lane = pa && pa->isObj() ? pa->find(pid) : nullptr;
    check(lane && lane->isArr() && lane->size() >= 3, "volume automation on the track");
    if (lane && lane->isArr() && lane->size() >= 3) check(num(lane->at(0), "v") < num(lane->at(lane->size() - 1), "v") && nearly(num(lane->at(lane->size() - 1), "b"), 16), "it rises to beat 16");
    const Value* tp = at(v, "tempo");
    check(tp && tp->isArr() && tp->size() >= 1 && nearly(num(tp->at(tp->size() - 1), "bpm"), 100) && nearly(num(tp->at(tp->size() - 1), "b"), 16), "the tempo change at beat 16");
    const Value* sg = at(v, "sigs");
    check(sg && sg->isArr() && sg->size() == 1 && nearly(num(sg->at(0), "n"), 3), "3/4 later in the song");
    check(count(v, "markers") == 2, "two markers");
  }
  const Value* rfx = at(ret, "fx");
  check(rfx && rfx->size() == 1 && str(rfx->at(0), "type") == "hall", "the return's Reverb");
  std::printf("     report:\n");
  for (auto& l : rep.lines()) std::printf("       %s\n", l.c_str());

  // as a song file: saved, opened again, everything still there; asked twice, made once
  const std::string made = imports::toSongFile(file, err);
  check(!made.empty() && fs::exists(fs::u8path(made)), "the set as a song file" + (err.empty() ? "" : ": " + err));
  check(imports::toSongFile(file, err) == made, "made once for the same set");
  if (!made.empty()) {
    song::Song again;
    check(again.open(made, err), "that file opens");
    const Value* T2 = at(again.value(), "tracks");
    check(T2 && T2->size() == 4 && count(T2->at(2), "clips") == 1 && count(T2->at(0), "fx") == 2, "with its tracks, the recording and the effects");
  }

  // files that are not sets
  {
    std::ofstream(dir / "broken.als", std::ios::binary) << "not a set at all";
    imports::Project b;
    std::string e;
    const bool r1 = imports::readForeign((dir / "broken.als").string(), b, e);
    check(!r1 && !e.empty(), "a broken file is refused with a reason: " + e);
    writeGzip(dir / "other.als", "<?xml version=\"1.0\"?><Ableton><GroupDevicePreset/></Ableton>");
    e.clear();
    const bool r2 = imports::readForeign((dir / "other.als").string(), b, e);
    check(!r2 && !e.empty(), "a file without a Live Set too: " + e);
  }
  return 0;
}

// a small project saved by Bitwig Studio 6 (tests/data): five tracks, notes, two recordings that are not beside it
int bitwigProject() {
  const std::string file = (fs::u8path(FN_SOURCE_DIR) / "tests/data/truth.bwproject").string();
  check(imports::isForeign(file) && imports::foreignApp(file) == "Bitwig Studio", "a .bwproject is a project of Bitwig Studio");
  imports::Project p;
  std::string err;
  check(imports::readForeign(file, p, err), "it reads" + (err.empty() ? "" : ": " + err));
  size_t clips = 0, notes = 0, autos = 0;
  for (auto& t : p.tracks) { clips += t.clips.size(); autos += t.autos.size(); for (auto& c : t.clips) notes += c.notes.size(); }
  check(p.tracks.size() == 5 && clips == 5 && notes == 8 && autos == 1, "5 tracks, 5 clips, 8 notes, 1 automation lane: " + std::to_string(p.tracks.size()) + ", " + std::to_string(clips) + ", " + std::to_string(notes) + ", " + std::to_string(autos));
  check(p.panLaw == 1 && p.sameLevel, "it pans as Bitwig does, and is as loud");
  imports::Built b;
  check(imports::build(p, b, err) && b.song.get("panLaw").isArr() && b.report.notesN == 17, "and a song is made from it, its loops played out: 17 notes, " + std::to_string(b.report.notesN));
  return 0;
}

// a small project as REAPER writes it: two tracks in a folder, notes, a volume line, a pan
int reaperProject() {
  const fs::path f = fs::temp_directory_path() / "fn-imports-rpr.rpp";
  std::ofstream(f, std::ios::binary) << R"RPP(<REAPER_PROJECT 0.1 "7.30/macOS-arm64" 1798615585
  TEMPO 128 4 4
  MASTER_VOLUME 1 0 -1 -1 1
  <TRACK
    NAME Drums
    VOLPAN 0.5 0 -1 -1 1
    MUTESOLO 0 0 0
    ISBUS 1 1
  >
  <TRACK
    NAME Kick
    VOLPAN 1 -0.5 -1 -1 1
    MUTESOLO 0 0 0
    ISBUS 2 -1
    <VOLENV2
      ACT 1 -1
      PT 0 1 0
      PT 2 0.5 0
    >
    <ITEM
      POSITION 0
      LENGTH 1.875
      LOOP 0
      MUTE 0 0
      NAME Beat
      VOLPAN 1 0 1 -1
      <SOURCE MIDI
        HASDATA 1 960 QN
        E 0 90 24 64
        E 480 80 24 00
        E 480 90 26 50
        E 480 80 26 00
        E 2400 b0 7b 00
      >
    >
  >
>
)RPP";
  check(imports::isForeign(f.string()) && imports::foreignApp(f.string()) == "REAPER", "a .rpp is a project of REAPER");
  imports::Project p = previousProject();
  std::string err;
  const bool ok = imports::readForeign(f.string(), p, err);
  check(ok, "it reads" + (err.empty() ? "" : ": " + err));
  size_t clips = 0, notes = 0, autos = 0;
  for (auto& t : p.tracks) { clips += t.clips.size(); autos += t.autos.size(); for (auto& c : t.clips) notes += c.notes.size(); }
  check(p.tracks.size() == 2 && clips == 1 && notes == 2 && autos == 1, "2 tracks, 1 clip, 2 notes, 1 automation lane: " + std::to_string(p.tracks.size()) + ", " + std::to_string(clips) + ", " + std::to_string(notes) + ", " + std::to_string(autos));
  check(p.panLaw == 2 && p.sameLevel, "it pans as REAPER does, and is as loud");
  check(p.markers.empty() && p.masterDevices.empty(), "REAPER replaces data from the previous project");
  imports::Built b;
  check(imports::build(p, b, err) && nearly(b.song.get("bpm").num(), 128, 1e-9), "and a song is made from it, at its tempo");
  std::error_code ec;
  fs::remove(f, ec);
  return 0;
}

// FL Studio, Studio One and Pro Tools: small public projects (tests/data/imports)
void otherPrograms() {
  struct Want { const char* file; const char* app; size_t tracks, clips, notes; };
  const Want all[] = {{"pyflp.flp", "FL Studio", 13, 64, 192}, {"ccprobe.song", "Studio One", 1, 1, 1}, {"TestPTX.ptx", "Pro Tools", 6, 6, 29}, {"goodplaylists2.ptf", "Pro Tools", 4, 13, 0}};
  for (const Want& w : all) {
    const std::string file = (fs::u8path(FN_SOURCE_DIR) / "tests/data/imports" / w.file).string();
    check(imports::isForeign(file) && imports::foreignApp(file) == w.app, std::string(w.file) + " is a project of " + w.app);
    imports::Project p = previousProject();
    std::string err;
    const bool ok = imports::readForeign(file, p, err);
    check(ok, std::string(w.file) + " reads" + (err.empty() ? "" : ": " + err));
    size_t clips = 0, notes = 0;
    for (auto& t : p.tracks) { clips += t.clips.size(); for (auto& c : t.clips) notes += c.notes.size(); }
    std::printf("%s: %s, %.2f bpm, %zu tracks, %zu clips, %zu notes\n", w.file, p.app.c_str(), p.bpm, p.tracks.size(), clips, notes);
    check(p.tracks.size() == w.tracks && clips == w.clips && notes == w.notes, std::string(w.file) + ": tracks, clips and notes");
    const bool oldMarker = std::any_of(p.markers.begin(), p.markers.end(), [](const auto& m) { return m.name == "Old marker"; });
    const bool oldDevice = std::any_of(p.masterDevices.begin(), p.masterDevices.end(), [](const auto& d) { return d.name == "Old device"; });
    check(p.panLaw != 3 && !oldMarker && !oldDevice, std::string(w.file) + ": previous project data is cleared");
    if (p.app == "Pro Tools") check(nearly(p.bpm, 120), std::string(w.file) + ": uses the Pro Tools reader's 120 BPM default");
    imports::Built b;
    check(ok && imports::build(p, b, err), std::string(w.file) + ": a song is made from it");
    imports::Report rep;
    check(imports::openForeign(file, rep, err) != nullptr, std::string(w.file) + " opens" + (err.empty() ? "" : ": " + err));
    for (auto& l : rep.lines()) std::printf("  %s\n", l.c_str());
  }
}

// a Studio One song with a recording, an effect channel and a send, written here: the public one holds a single note
void studioOneAudio(const std::string& dir) {
  const fs::path at = fs::u8path(dir) / "s1";
  std::error_code ec;
  fs::create_directories(at, ec);
  std::ofstream(at / "beat.wav", std::ios::binary) << "RIFF";  // only its name matters here
  const std::string song = "\xEF\xBB\xBF<?xml version=\"1.0\"?><Song><Attributes x:id=\"Root\"><Attributes x:id=\"timeContext\"><TempoMap x:id=\"tempoMap\">"
      "<TempoMapSegment start=\"0\" tempo=\"0.4\"/></TempoMap></Attributes><List x:id=\"Tracks\"><MediaTrack mediaType=\"Audio\" name=\"Drums\" color=\"FF112233\">"
      "<UID x:id=\"channelID\" uid=\"{A}\"/><List x:id=\"Events\"><AudioEvent clipID=\"{W}\" start=\"4\" length=\"0.8\" offset=\"0.4\" timeFormat=\"0\"/></List></MediaTrack></List></Attributes></Song>";
  const std::string pool = "<MediaPool><Attributes x:id=\"rootFolder\"><AudioClip mediaID=\"{W}\"><Url x:id=\"path\" url=\"file:///gone/beat.wav\"/></AudioClip></Attributes></MediaPool>";
  const std::string mixer = "<AudioMixer><Attributes x:id=\"channels\"><ChannelGroup name=\"AudioTrack\"><AudioTrackChannel gain=\"0.5\" pan=\"0.75\"><UID x:id=\"uniqueID\" uid=\"{A}\"/>"
      "<Attributes x:id=\"Sends\"><Attributes name=\"Send01\" level=\"0.25\" prefader=\"1\"><Connection x:id=\"destination\" objectID=\"{F}/Input\"/></Attributes></Attributes>"
      "</AudioTrackChannel></ChannelGroup><ChannelGroup name=\"AudioEffect\"><AudioEffectChannel gain=\"1\" label=\"Room\"><UID x:id=\"uniqueID\" uid=\"{F}\"/></AudioEffectChannel></ChannelGroup></Attributes></AudioMixer>";
  fm::zip::Writer w;
  w.add("Song/song.xml", song, true);
  w.add("Song/mediapool.xml", pool, true);
  w.add("Devices/audiomixer.xml", mixer, false);
  w.finish();
  const std::string file = (at / "made.song").string();
  std::ofstream(file, std::ios::binary) << w.take();
  imports::Project p;
  std::string err;
  const bool ok = imports::readForeign(file, p, err);
  check(ok && p.tracks.size() == 2 && nearly(p.bpm, 150, 1e-9), "a Studio One song with an effect channel: 2 tracks at 150 bpm " + err);
  if (!ok || p.tracks.size() != 2 || p.tracks[0].clips.size() != 1 || p.tracks[0].sends.size() != 1) { check(false, "its clip and send"); return; }
  const imports::FTrack& t = p.tracks[0];
  const imports::FClip& c = t.clips[0];
  check(nearly(c.start, 4, 1e-9) && nearly(c.len, 2, 1e-9) && nearly(c.off, 1, 1e-9) && !c.file.empty(), "seconds become beats, the recording is found beside the song");
  check(nearly(t.vol, 0.5, 1e-9) && nearly(t.pan, 0.5, 1e-9) && nearly(t.sends[0], 0.25, 1e-9) && t.sendPre[0] && t.color == 0xff112233u, "level, pan, send and colour");
}

// ---- damaged and unfriendly files: no crash, no number that is not a number, no memory without end, nothing read
// from beside the project by a name that should be a plain file name.
void be32(std::string& o, uint32_t v) { for (int i = 3; i >= 0; --i) o.push_back((char)(v >> (8 * i))); }
// Bitwig's tree: an object is its class, then (key, type, value) until the key 0
std::string bwObj(const std::string& fields, uint32_t cls = 2) { std::string o; be32(o, cls); o += fields; be32(o, 0); return o; }
std::string bwF(uint32_t key, int type, const std::string& v) { std::string o; be32(o, key); o.push_back((char)type); return o + v; }
std::string bwInt(uint32_t key, int v) { return bwF(key, 0x01, std::string(1, (char)v)); }
std::string bwDouble(uint32_t key, double v) { uint64_t x; std::memcpy(&x, &v, 8); std::string b; be32(b, (uint32_t)(x >> 32)); be32(b, (uint32_t)x); return bwF(key, 0x07, b); }
std::string bwText(uint32_t key, const std::string& t) { std::string b; be32(b, (uint32_t)t.size()); return bwF(key, 0x08, b + t); }
std::string bwO(uint32_t key, const std::string& fields) { return bwF(key, 0x09, bwObj(fields)); }
std::string bwList(uint32_t key, const std::vector<std::string>& each) { std::string b; for (auto& f : each) b += bwObj(f); be32(b, 3); return bwF(key, 0x12, b); }
// a project with one track that holds one clip
void bwProject(const fs::path& to, const std::string& clip, const std::string& more, bool audio = false) {
  std::string end;
  be32(end, 3);
  const std::string track = bwInt(2343, audio ? 1 : 0) + bwO(11256, bwO(11662, bwF(543, 0x12, clip + end)));
  std::string d = "BtWg" + std::string(42, '0');
  d.replace(16, 8, "0000002e");
  d += bwObj(bwO(400, more) + bwO(1245, bwList(1246, {track})));
  std::ofstream(to, std::ios::binary) << d;
}
std::string bwClip(const std::string& lines, double len, uint32_t cls) {
  return bwObj(bwDouble(687, 0) + bwDouble(38, len) + bwO(10985, bwO(4329, bwO(1180, lines))), cls);
}

void setHome(const std::string& to) {
#ifdef _WIN32
  _putenv_s("HOME", to.c_str());
#else
  setenv("HOME", to.c_str(), 1);
#endif
}

void damagedFiles(const std::string& out) {
  const fs::path at = fs::u8path(out) / "damaged", proj = at / "project";
  std::error_code ec;
  fs::remove_all(at, ec);
  fs::create_directories(proj / "samples", ec);
  fs::create_directories(at / "home/Documents/Image-Line/FL Studio", ec);
  std::ofstream(at / "secret.wav", std::ios::binary) << "RIFF";
  const double nan = std::nan(""), inf = std::numeric_limits<double>::infinity();
  imports::Project p;
  std::string err;

  // Bitwig: numbers that are not numbers
  {
    const std::string note1 = bwDouble(687, nan) + bwDouble(38, 1), note2 = bwDouble(687, 1) + bwDouble(38, inf);
    const std::string lines = bwList(6347, {bwInt(238, 60) + bwList(543, {note1, note2})});
    const fs::path f = proj / "nan.bwproject";
    bwProject(f, bwClip(lines, 4, 2), bwO(529, bwDouble(712, nan)) + bwO(10972, bwList(543, {bwDouble(687, nan), bwDouble(687, inf)})));
    const bool ok = imports::readBitwig(f.string(), p, err);
    bool finite = std::isfinite(p.bpm);
    for (auto& m : p.markers) finite = finite && std::isfinite(m.b);
    size_t notes = 0;
    for (auto& t : p.tracks) for (auto& c : t.clips) for (auto& n : c.notes) { ++notes; finite = finite && std::isfinite(n.s) && std::isfinite(n.l); }
    check(ok && p.tracks.size() == 1 && p.tracks[0].kind == imports::FTrack::Midi &&
              notes == 2 && p.markers.size() == 2 && finite && p.bpm == 120,
          "a Bitwig project with NaN and infinity imports both notes and both markers with finite values " + err);
  }
  // Bitwig: a recording whose name walks out of the project
  {
    const std::string file = bwO(4766, bwText(1298, "../secret.wav"));
    const std::string ev = bwDouble(687, 0) + bwDouble(38, 4) + bwO(648, bwO(525, bwO(1204, file)));
    const fs::path f = proj / "walk.bwproject";
    bwProject(f, bwClip(bwList(6347, {bwList(543, {ev})}), 4, 238), "", true);
    const bool ok = imports::readBitwig(f.string(), p, err);
    const bool one = ok && !p.tracks.empty() && p.tracks[0].clips.size() == 1;
    check(one && p.tracks[0].clips[0].file.empty() && p.tracks[0].clips[0].fileName == "secret.wav", "a sound's name cannot walk out of a Bitwig project");
  }
  // FL Studio: a %folder% path that walks out of that folder
  {
    setHome((at / "home").string());
    std::string ev;
    auto word = [&](int id, int v) { ev.push_back((char)id); ev.push_back((char)v); ev.push_back(0); };
    auto blob = [&](int id, const std::string& s) { ev.push_back((char)id); ev.push_back((char)s.size()); ev += s; };
    word(64, 0);
    blob(196, std::string("%x%/../../../../secret.wav") + '\0');
    word(65, 1);
    std::string note(24, '\0');
    note[8] = 96;
    note[12] = 60;
    note[21] = 100;
    blob(224, note);
    std::string d = "FLhd";
    d.append("\x06\0\0\0\0\0\x01\0\x60\0", 10);
    d += "FLdt";
    for (int i = 0; i < 4; ++i) d.push_back((char)(ev.size() >> (8 * i)));
    d += ev;
    const fs::path f = proj / "walk.flp";
    std::ofstream(f, std::ios::binary) << d;
    const bool ok = imports::readFlStudio(f.string(), p, err);
    std::string got = "no sampler";
    for (auto& t : p.tracks) for (auto& dev : t.devices) for (auto& s : dev.samples) got = s.file;
    check(ok && got.empty(), "a %folder% path of FL Studio cannot walk out of that folder: '" + got + "' " + err);
  }
  // Studio One: a length that is not a number, and a notes file of endless tiny entries
  {
    auto song = [&](const std::string& musicx) {
      fm::zip::Writer w;
      w.add("Song/song.xml", "<?xml version=\"1.0\"?><Song><Attributes x:id=\"Root\"><List x:id=\"Tracks\"><MediaTrack mediaType=\"Music\" name=\"K\">"
            "<List x:id=\"Events\"><MusicPart clipID=\"{M}\" start=\"0\" length=\"4\"/></List></MediaTrack></List></Attributes></Song>", true);
      w.add("Song/mediapool.xml", "<MediaPool><MusicClip mediaID=\"{M}\"><Url x:id=\"dataPath\" url=\"media:///Performances/a.musicx\"/></MusicClip></MediaPool>", true);
      w.add("Performances/a.musicx", musicx, true);
      w.finish();
      const fs::path f = proj / "bad.song";
      std::ofstream(f, std::ios::binary) << w.take();
      return imports::readStudioOne(f.string(), p, err);
    };
    const auto notes = [&] { size_t n = 0; for (auto& t : p.tracks) for (auto& c : t.clips) n += c.notes.size(); return n; };
    const auto reportedDamage = [&] {
      return std::find(p.notes.begin(), p.notes.end(), "part of a damaged performance") != p.notes.end();
    };
    const std::string real = std::string("{i\x06" "events[{i\x05" "pitchi<}");
    check(song(real + "]}") && p.tracks.size() == 1 && notes() == 1 && !reportedDamage(),
          "a Studio One read replaces the previous project with its own track and note");
    const char nanLength[] = "]i\x01" "aSd\x7f\xc0\0\0}";
    check(song(real + std::string(nanLength, sizeof nanLength - 1)) && notes() == 1 && reportedDamage(),
          "a Studio One text whose length is NaN is reported while earlier notes are kept");
    check(song(real + std::string(5000000, 'T') + "]}") && notes() == 0, "a Studio One notes file with millions of entries is left out");
  }
  // files far larger than any project of that kind: refused before they are read into memory
  {
    auto huge = [&](const fs::path& f, const std::string& head, uint64_t size) {
      std::ofstream(f, std::ios::binary) << head;
      fs::resize_file(f, size, ec);  // sparse: takes no room on disk
    };
    const fs::path rpp = proj / "huge.rpp";
    huge(rpp, "<REAPER_PROJECT 0.1\n  <TRACK\n  >\n>\n", 600ull << 20);
    check(!imports::readReaper(rpp.string(), p, err) && err == "is too big", "a 600 MB .rpp is refused: " + err);
    const fs::path als = proj / "huge.als";
    huge(als, "<?xml version=\"1.0\"?><Ableton/>", 600ull << 20);
    std::string xml;
    check(!imports::abletonXml(als.string(), xml, err) && err == "is too big", "a 600 MB .als is refused: " + err);
    const fs::path bw = proj / "huge.bwproject";
    bwProject(bw, bwClip("", 4, 2), "");
    fs::resize_file(bw, 600ull << 20, ec);
    check(!imports::readBitwig(bw.string(), p, err) && err == "is too big", "a 600 MB .bwproject is refused: " + err);
    fs::remove(rpp, ec);
    fs::remove(als, ec);
    fs::remove(bw, ec);
  }
  // two threads turning Simplers into Samplers at once (the window and Together): run under -fsanitize=thread
  {
    imports::FDevice d;
    d.kind = "ableton:OriginalSimpler";
    d.name = "Simpler";
    d.instrument = true;
    imports::FSample s;
    s.file = s.fileName = "a.wav";
    d.samples.push_back(s);
    size_t made[2] = {0, 0};
    auto run = [&](int i) {
      for (int k = 0; k < 20; ++k) {
        std::vector<imports::Made> m;
        imports::Report r;
        imports::translateChain({d}, true, m, r);
        for (auto& x : m) made[i] += x.sounds.size();
      }
    };
    std::thread other(run, 1);
    run(0);
    other.join();
    check(made[0] == 20 && made[1] == 20, "two threads translate at once");
  }
}

void reaperTiming(const fs::path& out) {
  const fs::path file = out / "timing.rpp";
  alsfix::writeTone(out / "section.wav", 16);
  std::string wav = "RF64";
  fm::zip::wr32(wav, 0xffffffffu);
  wav += "WAVEds64";
  fm::zip::wr32(wav, 28);
  fm::zip::wr64(wav, 192072);  // file size minus 8
  fm::zip::wr64(wav, 192000);  // 48,000 stereo PCM frames
  fm::zip::wr64(wav, 48000);
  fm::zip::wr32(wav, 0);
  wav += "fmt ";
  fm::zip::wr32(wav, 16);
  fm::zip::wr16(wav, 1);
  fm::zip::wr16(wav, 2);
  fm::zip::wr32(wav, 48000);
  fm::zip::wr32(wav, 192000);
  fm::zip::wr16(wav, 4);
  fm::zip::wr16(wav, 16);
  wav += "data";
  fm::zip::wr32(wav, 0xffffffffu);
  wav.append(192000, '\0');
  std::ofstream(out / "rf64.wav", std::ios::binary) << wav;
  {
    std::ofstream f(file, std::ios::binary);
    f << "<REAPER_PROJECT 0.1 7.30\nTEMPO 120 4 4\n<TRACK\n";
    for (const int seconds : {4, 8, 3}) {
      f << "<ITEM\nLENGTH " << seconds << "\nLOOP 1\nSOFFS " << (seconds == 3 ? 5 : 0) << '\n'
        << "<SOURCE SECTION\nSTARTPOS 10\nLENGTH 4\n<SOURCE WAVE\nFILE section.wav\n>\n>\n>\n";
    }
    f << "<ITEM\nLENGTH 2\nLOOP 1\n<SOURCE WAVE\nFILE rf64.wav\n>\n>\n>\n>\n";
  }
  std::string err;
  imports::Project p;
  bool ok = imports::readForeign(file.string(), p, err) && p.tracks.size() == 1 && p.tracks[0].clips.size() == 4;
  check(ok, "the four REAPER source items read");
  if (ok) {
    const auto& c = p.tracks[0].clips;
    check(!c[0].loop && nearly(c[0].off, 20) && nearly(c[0].len, 8), "a REAPER section starts at its offset without a spurious repeat");
    check(c[1].loop && nearly(c[1].off, 20) && nearly(c[1].loopA, 20) && nearly(c[1].loopB, 28),
          "a repeated REAPER section wraps inside its source range");
    check(c[2].loop && nearly(c[2].off, 22) && nearly(c[2].loopA, 20), "a take offset past the section wraps relative to its start");
    check(c[3].loop && nearly(c[3].loopB, 2), "REAPER loops an RF64 recording using the ds64 data length");
  }

  std::ofstream(file, std::ios::binary) << R"(<REAPER_PROJECT 0.1 7.30
TEMPO 60 4 4
<TEMPOENVEX
PT 0 60 0
PT 10 180 1 262147
>
<TRACK
>
>
)";
  check(imports::readForeign(file.string(), p, err, false) && p.tempo.size() == 1 && p.sigs.size() == 1 &&
        nearly(p.tempo[0].b, 20) && nearly(p.sigs[0].b, 20) && p.sigs[0].n == 3 && p.sigs[0].d == 4,
        "REAPER puts the 3/4 change on the same beat as the end of the ramp");

  std::ofstream(file, std::ios::binary) << R"(<REAPER_PROJECT 0.1 7.30
TEMPO 60 4 4
<TEMPOENVEX
PT 0 60 1
PT 4 180 1
>
<TRACK
<ITEM
POSITION 3
LENGTH 4
LOOP 0
FADEIN 1 2 0
FADEOUT 1 1 0
<SOURCE WAVE
FILE section.wav
>
>
>
>
)";
  ok = imports::readForeign(file.string(), p, err) && p.tracks.size() == 1 && p.tracks[0].clips.size() == 1;
  check(ok && nearly(p.tracks[0].clips[0].fi, 4) && nearly(p.tracks[0].clips[0].fo, 3),
        "REAPER fades in over a tempo change and fades out at the new tempo");
  imports::Report report;
  const auto s = imports::openForeign(file.string(), report, err);
  if (s && s->tracks.size() == 1 && s->tracks[0].clips.size() == 1) {
    const auto& c = s->tracks[0].clips[0];
    check(nearly(s->tempo.span(c.start, c.start + c.fi), 2) &&
          nearly(s->tempo.span(c.start + c.len - c.fo, c.start + c.len), 1),
          "REAPER fades keep their source durations in the song");
  } else check(false, "the REAPER song with fades opens");

  std::ofstream(file, std::ios::binary) << R"(<REAPER_PROJECT 0.1 7.30
TEMPO 60 4 4
<TEMPOENVEX
PT 0 60 0
PT 4 180 1
>
<TRACK
<ITEM
POSITION 1
LENGTH 2
LOOP 0
FADEIN 1 1 0
FADEOUT 1 0.5 0
<SOURCE WAVE
FILE section.wav
>
>
>
>
)";
  const auto ramp = imports::openForeign(file.string(), report, err);
  const bool hasClip = ramp && ramp->tracks.size() == 1 && ramp->tracks[0].clips.size() == 1;
  check(hasClip, "the REAPER item inside a tempo ramp opens");
  if (hasClip) {
    const auto& c = ramp->tracks[0].clips[0];
    check(nearly(ramp->tempo.span(c.start, c.start + c.fi), 1) &&
          nearly(ramp->tempo.span(c.start + c.len - c.fo, c.start + c.len), 0.5),
          "REAPER fades keep their durations inside a tempo ramp");
  }
}

void audioOffsets() {
  imports::Project p;
  p.tracks.resize(1);
  p.tracks[0].kind = imports::FTrack::Audio;
  imports::FClip c;
  c.midi = false;
  c.file = "tone.wav";  // build prepares the request without opening the audio
  c.len = 12;
  c.loop = true;
  c.loopA = 4;
  c.loopB = 8;
  p.tracks[0].clips.push_back(c);
  c.start = 4;
  c.len = 8;
  c.off = -2;
  c.loop = false;
  p.tracks[0].clips.push_back(c);
  c.off = -8;
  p.tracks[0].clips.push_back(c);
  c.start = 16;
  c.len = 8;
  c.off = 1;
  c.loop = c.warped = true;
  c.loopA = -2;
  c.loopB = 4;
  c.warp = {{0, 0}, {1, 3}};
  p.tracks[0].clips.push_back(c);
  imports::Built b;
  std::string err;
  const bool ok = imports::build(p, b, err);
  const auto& a = b.audio;
  check(ok && a.size() >= 2 && nearly(a[0].off, 0) && nearly(a[0].len, 8) &&
        nearly(a[1].start, 8) && nearly(a[1].off, 4) && nearly(a[1].len, 4), "the first loop pass keeps its lead-in");
  check(ok && a.size() >= 3 && nearly(a[2].start, 6) && nearly(a[2].len, 6) && nearly(a[2].off, 0),
        "a negative unwarped offset is silent before the recording starts");
  check(ok && a.size() == 5 && a[3].warped && a[3].warp.size() == 2 && nearly(a[3].warp[0].beat, 2) &&
        nearly(a[3].off, 3) && nearly(a[4].off, 0), "negative warped loop positions share one shift and silent pieces are skipped");

  c = p.tracks[0].clips[1];
  for (const double pitch : {-20000., 20000.}) {
    c.off = 1;
    c.pitch = pitch;
    p.tracks[0].clips = {c};
    check(imports::build(p, b, err) && a.size() == 1 && a[0].warped && a[0].warp.size() == 2 &&
          std::isfinite(a[0].off) && a[0].off > 0 && std::isfinite(a[0].warp[1].beat) && a[0].warp[1].beat > 0,
          pitch < 0 ? "extreme negative repitch stays finite" : "extreme positive repitch keeps distinct warp beats");
  }
  p.tempoRamp0 = false;
  p.tempo = {{4, 240, false}};
  c.pitch = 0;
  c.off = -2;
  p.tracks[0].clips = {c};
  c.start = 4;
  c.len = 20;
  c.off = 0;
  c.loop = true;
  c.loopA = 4;
  c.loopB = 8;
  p.tracks[0].clips.push_back(c);
  check(imports::build(p, b, err) && a.size() == 3 && nearly(a[0].start, 8) && nearly(a[0].len, 4) &&
        nearly(a[1].start, 4) && nearly(a[1].len, 16) && nearly(a[2].start, 20) && nearly(a[2].off, 4),
        "unwarped lead-in and loop duration follow the source clock after a tempo change");

  c = p.tracks[0].clips[0];
  c.scene = 0;
  p.launcher = true;
  p.tracks[0].clips = {c};
  check(imports::build(p, b, err) && a.size() == 1 && !a[0].scene.empty() &&
        nearly(a[0].start, 0) && nearly(a[0].len, 8) && nearly(a[0].off, -2),
        "an unwarped launcher clip keeps the silence before its audio starts");
}

void bitwigLoopFades(const fs::path& out) {
  // The Bitwig tree fields used by the reader. These objects need no plug-in ZIP or external sound.
  auto be32 = [](uint32_t n) {
    std::string bytes;
    for (int i = 3; i >= 0; --i) bytes += (char)(n >> (8 * i));
    return bytes;
  };
  auto numField = [&](uint32_t key, uint32_t n) { return be32(key) + '\x03' + be32(n); };
  auto floatField = [&](uint32_t key, float n) { return be32(key) + '\x06' + be32(std::bit_cast<uint32_t>(n)); };
  auto object = [&](uint32_t cls, const std::string& fields) { return be32(cls) + fields + be32(0); };
  auto objField = [&](uint32_t key, const std::string& o) { return be32(key) + '\x09' + o; };
  auto list = [&](uint32_t key, const std::string& items) { return be32(key) + '\x12' + items + be32(3); };
  auto event = [&](int start, int len, int fi, int fo) {
    const std::string file = object(1193, {});
    const std::string sample = objField(648, object(40, objField(525, object(41, objField(1204, file)))));
    return object(42, numField(687, start) + numField(38, len) + numField(4697, fi) + numField(4698, fo) + sample);
  };
  auto body = [&](const std::string& events) {
    const std::string lanes = objField(1180, object(43, list(6347, object(44, list(543, events)))));
    return objField(10985, object(45, objField(4329, object(46, lanes))));
  };
  const std::string loop = objField(10971, object(47, numField(2449, 1) +
    objField(2450, object(48, numField(687, 4) + numField(38, 8)))));
  const std::string clip = object(238, numField(687, 16) + numField(38, 16) + numField(6471, 3) + numField(6472, 3) +
    body(event(0, 4, 0, 1) + event(4, 8, 2, 1)) + loop);
  std::string bytes(42, '\0');
  bytes.replace(0, 4, "BtWg");
  bytes.replace(16, 8, "0000002a");
  const fs::path file = out / "loop-fades.bwproject";
  auto writeProject = [&](const std::string& clips, const std::string& automation) {
    const std::string arranger = objField(11256, object(49, objField(11662, object(50, list(543, clips)))));
    const std::string track = object(51, numField(2343, 1) + arranger + automation);
    // The tempo dial is object 3, after the root and the project, for the automation target's reference.
    const std::string project = objField(400, object(53, objField(529, object(55, {}))));
    const std::string top = project + objField(1245, object(52, list(1246, track)));
    std::ofstream(file, std::ios::binary) << bytes + object(54, top);
  };
  writeProject(clip, {});
  imports::Project p;
  std::string err;
  const bool ok = imports::readForeign(file.string(), p, err, false) && p.tracks.size() == 1;
  const std::vector<imports::FClip> clips = ok ? p.tracks[0].clips : std::vector<imports::FClip>{};
  check(clips.size() == 3 && nearly(clips[0].start, 16) && nearly(clips[0].off, 0) && nearly(clips[0].len, 4) &&
        nearly(clips[1].start, 20) && nearly(clips[2].start, 28) && nearly(clips[2].off, 4),
        "a Bitwig loop keeps the audio event in its lead-in");
  check(clips.size() == 3 && nearly(clips[0].fi, 3) && nearly(clips[0].fo, 1) &&
        nearly(clips[1].fi, 2) && nearly(clips[1].fo, 1) && nearly(clips[2].fi, 2) && nearly(clips[2].fo, 3),
        "Bitwig keeps clip-end fades and each loop pass's event fades");

  const std::string full = object(238, numField(687, 16) + numField(38, 24) + body(event(0, 12, 0, 0)) + loop);
  const std::string points = object(56, numField(687, 0) + floatField(655, 0.25f)) +
    object(56, numField(687, 16) + floatField(655, 0.75f));
  const std::string target = objField(675, object(57, be32(65) + '\x0b' + be32(3)));
  const std::string envelope = objField(11660, object(58, objField(13740, object(59, list(543, points)))));
  writeProject(full, objField(11721, object(60, list(1210, object(61, target + envelope)))));
  const bool withTempo = imports::readForeign(file.string(), p, err) && p.tracks.size() == 1 &&
    p.tempo.size() == 1 && nearly(p.tempo[0].b, 16) && p.tempo[0].bpm > p.bpm;
  if (withTempo) for (auto& c : p.tracks[0].clips) c.file = "tone.wav";
  imports::Built built;
  check(withTempo && imports::build(p, built, err) && built.audio.size() == 3 &&
        nearly(built.audio[1].start, 28) && nearly(built.audio[2].start, 36) && nearly(built.audio[2].off, 4),
        "Bitwig repeats an unwarped event on its loop's beats even when the song tempo changes");
}

void abletonFadesAndAutomation(const fs::path& out) {
  const fs::path file = out / "fades-auto.als";
  writeGzip(file, R"(<Ableton><LiveSet><Tracks>
<AudioTrack Id="8"><DeviceChain><Mixer>
<Volume><Manual Value="1"/><AutomationTarget Id="20"/></Volume>
<Pan><Manual Value="0"/><ArrangerAutomation><Events><FloatEvent Time="0" Value="0.5"/></Events></ArrangerAutomation></Pan>
</Mixer><MainSequencer><Sample><ArrangerAutomation><Events><AudioClip>
<CurrentStart Value="0"/><CurrentEnd Value="4"/><IsWarped Value="true"/>
<Fades><FadeInLength Value="3.5"/><FadeOutLength Value="0"/></Fades>
</AudioClip></Events></ArrangerAutomation></Sample></MainSequencer></DeviceChain>
<AutomationEnvelopes><Envelopes><AutomationEnvelope><EnvelopeTarget><PointeeId Value="20"/></EnvelopeTarget>
<Automation><Events><FloatEvent Time="-63072000" Value="0.25"/><FloatEvent Time="0" Value="0.25"/></Events></Automation>
</AutomationEnvelope></Envelopes></AutomationEnvelopes></AudioTrack>
<MidiTrack Id="9"><DeviceChain><Mixer><Volume><Manual Value="1"/><AutomationTarget Id="21"/></Volume>
<Pan><Manual Value="0"/><ArrangerAutomation><Events><FloatEvent Time="-63072000" Value="-0.5"/></Events></ArrangerAutomation></Pan>
</Mixer></DeviceChain>
<AutomationEnvelopes><Envelopes><AutomationEnvelope><EnvelopeTarget><PointeeId Value="21"/></EnvelopeTarget>
<Automation><Events><FloatEvent Time="4" Value="0.5"/><FloatEvent Time="8" Value="1"/></Events></Automation>
</AutomationEnvelope></Envelopes></AutomationEnvelopes></MidiTrack>
</Tracks></LiveSet></Ableton>)");
  imports::Project p;
  std::string err;
  const bool ok = imports::readForeign(file.string(), p, err, false) && p.tracks.size() == 2;
  check(ok, "the Ableton fade and automation set reads");
  if (!ok) return;
  const auto& clips = p.tracks[0].clips;
  check(clips.size() == 1 && nearly(clips[0].fi, 3.5) && nearly(clips[0].fo, 0), "an Ableton fade can cover more than half the clip");
  const auto& lanes = p.tracks[0].autos;
  const auto volume = std::find_if(lanes.begin(), lanes.end(), [](const auto& a) { return a.target == "vol"; });
  const auto pan = std::find_if(lanes.begin(), lanes.end(), [](const auto& a) { return a.target == "pan"; });
  check(volume != lanes.end() && volume->pts.size() == 1 && nearly(volume->pts[0].b, 0) &&
        volume->conv && nearly(volume->conv(volume->pts[0].v), 0.25), "Ableton envelope keeps a constant beat-zero gain");
  check(pan != lanes.end() && pan->pts.size() == 1 && nearly(pan->pts[0].v, 0.5), "Ableton inline automation also keeps a single point");
  const auto& later = p.tracks[1].autos;
  const auto late = std::find_if(later.begin(), later.end(), [](const auto& a) { return a.target == "vol"; });
  check(late != later.end() && late->pts.size() == 3 && nearly(late->pts[0].b, 0) &&
        late->conv && nearly(late->conv(late->pts[0].v), 0.5), "an Ableton envelope without a sentinel starts at its first gain");
  const auto constant = std::find_if(later.begin(), later.end(), [](const auto& a) { return a.target == "pan"; });
  check(constant != later.end() && constant->pts.size() == 1 && nearly(constant->pts[0].b, 0) &&
        nearly(constant->pts[0].v, -0.5), "an Ableton envelope with only a sentinel keeps its constant value");
}

void masterAutomation() {
  dev::DeviceDef plug;
  plug.name = "Test Effect";
  plug.path = "/none/Test Effect.vst3";
  plug.uid = "0123456789abcdef0123456789abcdef";
  plug.type = dev::plugType(plug.path, plug.uid);
  dev::Catalog::setPlugins({plug});
  imports::FDevice ext;
  ext.kind = "ableton:PluginDevice";
  ext.plugFormat = "vst3";
  ext.plugId = plug.uid;
  ext.name = plug.name;
  ext.knob = {{"plug-param", "p0"}, {"plug-on", "On"}};
  imports::FDevice comp;
  comp.kind = "ableton:Compressor2";
  comp.knob = {{"mix-percent", "DryWet"}};
  imports::Project p;
  p.tracks.resize(1);
  p.masterDevices = {ext, comp};
  p.masterAutos = {{"plug-param", {{0, 0.25, true}}, {}}, {"plug-on", {{0, 1, true}}, {}},
                   {"mix-percent", {{0, 25, true}, {4, 50, true}}, [](double v) { return v / 100; }}};
  std::string err;
  imports::Built b;
  const bool ok = imports::build(p, b, err);
  dev::Catalog::setPlugins({});
  const Value fx = b.song.get("mfx"), autos = b.song.get("pauto");
  check(ok && fx.size() == 2, "the test plug-in and built-in effect are on Master");
  if (!ok || fx.size() != 2) return;
  const std::string head = std::string("f:") + dev::kMasterId + ":";
  const std::string extId = head + str(fx.at(0), "id") + ":";
  const Value param = autos.get(extId + "p0");
  check(param.size() == 1 && nearly(num(param.at(0), "v"), 0.25) && !at(autos, (extId + "On").c_str()) &&
        b.report.autos == 2, "Master plug-in automation keeps its parameter and skips unmapped On");
  const Value mix = autos.get(head + str(fx.at(1), "id") + ":mix");
  const auto* def = dev::Catalog::get().fx("comp");
  const auto* dial = def ? def->param("mix") : nullptr;
  check(dial && mix.size() == 2 && nearly(num(mix.at(0), "v"), dial->toNorm(25)) &&
        nearly(num(mix.at(1), "v"), dial->toNorm(50)), "Master built-in automation converts both points before dial normalization");
}

// what was measured from the exports of the other programs
// a Logic project made by hand (the layout in imports/logic_read.cpp), and damaged Cubase files
int otherProjects() {
  const fs::path dir = fs::temp_directory_path() / "fortuan-imports-logic";
  fs::remove_all(dir);
  const fs::path bundle = dir / "Test.logicx";
  fs::create_directories(bundle / "Alternatives" / "000");
  auto le = [](std::string& d, size_t at, uint64_t v, int n) { for (int i = 0; i < n; ++i) d[at + i] = (char)(v >> (8 * i)); };
  std::string data("\x23\x47\xc0\xab", 4);
  data.resize(24, '\0');
  auto object = [&](const char* tag, uint32_t id, std::string body) {  // body starts 32 bytes into the object
    std::string o(32, '\0');
    o.replace(0, 4, std::string(tag, 4));
    le(o, 10, id, 4);
    le(o, 18, 0xffffffffu, 4);
    le(o, 22, 2, 4);
    o[26] = 2;
    le(o, 28, body.size(), 4);
    data += o + body;
  };
  auto events = [](const std::vector<std::string>& ev) { std::string b(4, '\0'); for (auto& e : ev) b += e; std::string end(16, '\0'); end[0] = (char)0xf1; return b + end; };
  auto event = [&](int status, uint32_t tick, size_t size) {
    std::string e(size, '\0');
    e[0] = (char)status;
    le(e, 4, tick, 4);
    for (size_t u = 16; u < size; u += 16) e[u + 7] = (char)0x80;
    return e;
  };
  std::string tempo = event(0x60, 38400, 32);
  tempo[23] = (char)0x88;
  le(tempo, 16, 1350000, 4);
  object("qSvE", 1, events({tempo}));
  std::string seq(400, '\0');  // MSeq: name at 52 of the object, then the content's start and length
  le(seq, 20, 4, 2);
  seq.replace(22, 4, "Bass");
  le(seq, 26 + 60, 3840, 4);
  object("qeSM", 7, seq);
  std::string note = event(0x90, 38400 + 960, 32);
  note[11] = 100;
  note[12] = 45;
  note[23] = (char)0x89;
  le(note, 28, 480, 4);
  object("qSvE", 8, events({note}));
  std::string place = event(0x20, 34560 + 3840, 80);
  le(place, 16, 3, 4);
  place[23] = (char)0x89;
  le(place, 28, 0x3fffffff, 4);
  le(place, 32, 7, 4);
  place[39] = (char)0x88;
  object("qSvE", 4, events({place}));
  std::ofstream(bundle / "Alternatives" / "000" / "ProjectData", std::ios::binary) << data;
  const std::string at = bundle.string();
  check(imports::isForeign(at) && imports::foreignApp(at) == "Logic", "a .logicx folder is a project of Logic");
  imports::Project p;
  std::string err;
  check(imports::readForeign(at, p, err), "it reads" + (err.empty() ? "" : ": " + err));
  const bool one = p.tracks.size() == 1 && p.tracks[0].clips.size() == 1 && p.tracks[0].clips[0].notes.size() == 1;
  check(one && nearly(p.bpm, 135, 1e-9), "135 bpm, one track, one region, one note");
  if (one) {
    const auto& c = p.tracks[0].clips[0];
    check(c.name == "Bass" && nearly(c.start, 4, 1e-9) && nearly(c.len, 4, 1e-9) && nearly(c.notes[0].s, 1, 1e-9) && nearly(c.notes[0].l, 0.5, 1e-9) && c.notes[0].p == 45,
          "the region is at bar 2, its note on beat 2");
  }
  // damaged files say so and never run past their end
  const fs::path cpr = dir / "Broken.cpr";
  std::string whole("RIF2\0\0\0\0\0\0\1\0NUND", 16);
  std::ofstream(cpr, std::ios::binary) << whole;
  imports::Project q;
  check(imports::foreignApp(cpr.string()) == "Cubase" && !imports::readForeign(cpr.string(), q, err), "an empty .cpr is refused");
  for (size_t n = 24; n < data.size(); n += 97) {
    std::ofstream(bundle / "Alternatives" / "000" / "ProjectData", std::ios::binary) << data.substr(0, n);
    imports::Project cut;
    imports::readForeign(at, cut, err);
  }
  check(true, "a cut Logic file does no harm");
  fs::remove_all(dir);
  return 0;
}

void measured() {
  check(nearly(al::FadeS(0.5, 0.0).at(0.5f), 0.1651, 2e-4) && nearly(al::FadeS(-0.9, 0.8).at(0.25f), 0.869, 3e-4), "a fade of Live, moved and bent");
  al::PanLaw law;
  law.kind = al::PanLaw::Power;
  law.k = std::sqrt(2.0);
  check(nearly(law.at(0.25), 1.17588, 1e-4) && nearly(law.at(-0.25), 0.78569, 1e-4) && nearly(law.at(0), 1, 1e-9), "Live's pan: 3 dB up at a side");
  law = al::PanLaw{al::PanLaw::Balance};
  check(nearly(law.at(-0.75), 0.25, 1e-9) && nearly(law.at(0.5), 1, 1e-9), "REAPER's pan and Cubase's: the other side goes down");
  law = al::PanLaw{al::PanLaw::Cubase};
  check(nearly(law.at(-0.5, true), 0.35355, 1e-5) && nearly(law.at(0, true), 0.70711, 1e-5) && nearly(law.at(-0.5), 0.5, 1e-9), "Cubase's mono sound: 3 dB down");
  law = al::PanLaw{al::PanLaw::Logic};
  check(nearly(law.at(-0.5), 0.25, 1e-9) && nearly(law.at(1, true), 1.41254, 1e-4) && nearly(law.at(0, true), 1, 1e-9), "Logic's pan: stereo squared, mono 3 dB up at a side");
  check(nearly(al::FadeS::reaper(1, 0).at(0.5f), 0.75, 1e-6) && nearly(al::FadeS::reaper(0, 0.5).at(0.5f), 0.28125, 1e-6) && nearly(al::FadeS::reaper(5, 0).at(0.25f), 0.15625, 1e-6), "REAPER's fades, straight, fast and S");
}

// a song as a WAV file of 32 bit numbers, as its export makes it
bool renderTo(song::Song& T, const fs::path& to, double beats, double rate) {
  song::useThalamus();
  auto e = song::makeEngine();
  e->setTempo(T.tempo);
  const std::string dir = to.parent_path().string();
  song::Engine::BounceJob j;
  j.rate = rate;
  std::string err;
  T.writeAudio(dir + "/sounds", err);
  j.scene = T.sceneJson(rate, dir + "/sounds");
  // warped recordings are made first, as the app makes them
  std::error_code ec;
  fs::create_directories(dir + "/warp", ec);
  bool warped = false;
  for (const song::Track& t : T.tracks)
    for (const song::Clip& c : t.clips) {
      std::string key;
      if (T.warpJob(c, "", key).empty()) continue;
      const std::string wav = dir + "/warp/" + song::Song::warpName(key) + ".wav", raw = wav + ".raw";
      const auto au = T.audio.find(c.buf);
      const int sr = au != T.audio.end() ? (int)std::lround(au->second.sr) : 48000;
      if (e->runJob(T.warpJob(c, raw, key)).find("\"ok\":true") == std::string::npos ||
          !song::Song::warpRawToWav(raw, wav, std::strtod(key.c_str() + key.rfind(',') + 1, nullptr), sr)) { std::printf("     a warped sound was not made\n"); continue; }
      T.warpWav[c.id] = wav;
      warped = true;
    }
  if (warped) j.scene = T.sceneJson(rate, dir + "/sounds");
  std::ofstream(dir + "/scene.json") << j.scene;
  j.autoList = T.autoListJson();
  j.out = to.string();
  j.to = beats;
  bool done = false, ok = false;
  e->bounce(j, dir, [&](bool o, std::string s) { done = true; ok = o; if (!o) std::printf("render: %s\n", s.c_str()); });
  for (int i = 0; i < 12000 && !done; ++i) { e->poll(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
  return ok;
}

// FN_DUMP=1: what was read of a set, to hold beside what its own program shows
void dump(const std::string& path) {
  imports::Project p;
  std::string err;
  if (!imports::readForeign(path, p, err)) return;
  struct Clean { const imports::Project& p; ~Clean() { std::error_code ec; if (!p.temp.empty()) fs::remove_all(fs::u8path(p.temp), ec); } } clean{p};
  std::printf("  %.3f bpm %d/%d, master %.3f, pan law %d\n", p.bpm, p.sigN, p.sigD, p.masterVol, p.panLaw);
  for (auto& t : p.tempo) std::printf("  tempo %.3f at %.3f\n", t.bpm, t.b);
  for (auto& m : p.markers) std::printf("  marker %.3f %s\n", m.b, m.name.c_str());
  for (size_t i = 0; i < p.tracks.size(); ++i) {
    auto& t = p.tracks[i];
    std::printf("  [%zu] %s \"%s\" vol %.3f pan %.2f%s%s in %d out %d", i, t.kind == imports::FTrack::Midi ? "midi" : t.kind == imports::FTrack::Audio ? "audio" : t.kind == imports::FTrack::Group ? "group" : "return",
                t.name.c_str(), t.vol, t.pan, t.mute ? " muted" : "", t.solo ? " solo" : "", t.parent, t.out);
    for (double v : t.sends) std::printf(" send %.3f", v);
    std::printf("\n");
    for (auto& d : t.devices) std::printf("      device %s%s\n", d.name.c_str(), d.on ? "" : " (off)");
    for (auto& c : t.clips) {
      std::printf("      clip %.3f +%.3f off %.3f%s%s \"%s\"", c.start, c.len, c.off, c.loop ? " loop" : "", c.mute ? " muted" : "", c.name.c_str());
      if (!c.midi) std::printf(" %s%s gain %.3f fades %.3f %.3f%s", c.fileName.c_str(), c.file.empty() ? " (not found)" : "", c.gain, c.fi, c.fo, c.warped ? " warped" : "");
      for (size_t n = 0; n < c.notes.size() && n < 5; ++n) std::printf(" (%.3f %d %d %.3f)", c.notes[n].s, c.notes[n].p, (int)std::lround(c.notes[n].v * 127), c.notes[n].l);
      std::printf("\n");
    }
    for (auto& a : t.autos) {
      std::printf("      auto %s:", a.target.c_str());
      for (size_t k = 0; k < a.pts.size() && k < 5; ++k) std::printf(" (%.3f %.3f)", a.pts[k].b, a.conv ? a.conv(a.pts[k].v) : a.pts[k].v);
      std::printf("\n");
    }
  }
}

int manySets(const std::string& dir, const std::string& save, double beats, double rate) {
  int n = 0, bad = 0;
  std::vector<fs::path> files;
  for (fs::recursive_directory_iterator it(fs::u8path(dir), fs::directory_options::skip_permission_denied), end; it != end; ++it) {
    const bool bundle = it->is_directory() && it->path().extension() == ".logicx";  // a Logic project is a folder
    if (bundle) it.disable_recursion_pending();
    if (bundle || (it->is_regular_file() && imports::isForeign(it->path().string()))) files.push_back(it->path());
  }
  std::sort(files.begin(), files.end());
  if (!save.empty()) fs::create_directories(save);
  for (auto& f : files) {
    ++n;
    imports::Report rep;
    std::string err;
    if (std::getenv("FN_DUMP")) dump(f.string());
    auto s = imports::openForeign(f.string(), rep, err);
    if (!s) { ++bad; std::printf("FAIL %s: %s\n", f.string().c_str(), err.c_str()); continue; }
    std::printf("ok   %s\n     %s, %d tracks, %d clips, %d notes, %d sounds (%d missing), %d automation lanes\n", f.string().c_str(), rep.app.c_str(), rep.tracks, rep.clips, rep.notesN,
                rep.sounds, rep.soundsMissing, rep.autos);
    for (auto& l : rep.lines()) std::printf("     %s\n", l.c_str());
    if (!save.empty()) {
      std::string e2;
      const std::string to = (fs::u8path(save) / (f.stem().string() + ".421")).string();
      if (!s->saveCopy(to, e2, false)) { ++bad; std::printf("FAIL saving %s: %s\n", to.c_str(), e2.c_str()); }
      else {
        song::Song again;
        if (!again.open(to, e2)) { ++bad; std::printf("FAIL opening %s again: %s\n", to.c_str(), e2.c_str()); }
        else if (beats > 0 && !renderTo(again, fs::u8path(save) / (f.stem().string() + ".wav"), beats, rate)) { ++bad; std::printf("FAIL rendering\n"); }
      }
    }
  }
  std::printf("%d sets, %d failed\n", n, bad);
  return bad ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "imports-out", sets, save;
  double beats = 0, rate = 48000;  // --render <beats>, with --save: each song's sound too
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
    else if (!std::strcmp(argv[i], "--sets")) sets = argv[i + 1];
    else if (!std::strcmp(argv[i], "--rate")) rate = std::atof(argv[i + 1]);
    else if (!std::strcmp(argv[i], "--render")) beats = std::atof(argv[i + 1]);
    else if (!std::strcmp(argv[i], "--save")) save = argv[i + 1];
  }
  if (!sets.empty()) return manySets(sets, save, beats, rate);
  fs::create_directories(out);
  const int r = ownSet(out) + bitwigProject() + reaperProject() + otherProjects();
  otherPrograms();
  studioOneAudio(out);
  damagedFiles(out);
  reaperTiming(out);
  audioOffsets();
  bitwigLoopFades(out);
  abletonFadesAndAutomation(out);
  masterAutomation();
  measured();
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return r || gFails ? 1 : 0;
}
