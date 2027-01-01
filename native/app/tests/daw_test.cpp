// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: DAWproject both ways. The test writes a project as other programs write one (names with spaces, seconds,
// plug-ins with their settings, the format's own devices, expressions, controllers, a clip launcher), opens it, looks at
// every part, writes it out again and opens that.
//   fortuan_native_daw_test --out DIR          (exit 0 = every check passed; DIR keeps the files, docs/imports/README.md says how to
//                                              check them against the format's own rules)
//   fortuan_native_daw_test --files DIR        opens every .dawproject under DIR and says what it found (a tool)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "devices/catalog.h"
#include "devices/song_link.h"
#include "files/audio.h"
#include "imports/build.h"
#include "imports/daw_read.h"
#include "json.h"
#include "rest/dawproject.h"
#include "song/song.h"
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
std::string bytesOf(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
bool says(const std::vector<std::string>& v, const char* t) { for (auto& l : v) if (l.find(t) != std::string::npos) return true; return false; }

const char* const kId = "0123456789ABCDEF0123456789ABCDEF";
void somePlugins() {
  dev::DeviceDef a = *dev::Catalog::get().fx("limit");
  a.name = "Test Synth";
  a.inst = true;
  a.path = "/none/Test Synth.vst3";
  a.uid = kId;
  a.type = dev::plugType(a.path, a.uid);
  a.group = "VST3";
  dev::DeviceDef b = a;
  b.name = "Test Echo";
  b.inst = false;
  b.path = "/none/Test Echo.clap";
  b.uid = "org.test.echo";
  b.type = dev::plugType(b.path, b.uid);
  dev::Catalog::setPlugins({a}, {b});  // the CLAP is findable, not offered
}

std::string theProject() {
  return R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<!-- as another program writes it -->
<Project version="1.0"><Application name="Other DAW" version="9.1"/>
<Transport><Tempo max="666" min="20" unit="bpm" value="120" id="tempo"/><TimeSignature denominator="4" numerator="4" id="sig"/></Transport>
<Structure>
 <Track contentType="notes" loaded="true" id="t1" name="Lead &amp; Bass" color="#ff8800"><Channel role="regular" destination="m" id="c1">
  <Devices>
   <Vst3Plugin deviceID="01234567-89ab-cdef-0123-456789abcdef" deviceName="Test Synth" deviceRole="instrument" loaded="true" id="d1">
    <Parameters><RealParameter parameterID="-5" max="1" min="0" unit="normalized" value="0.5" id="cut" name="Cutoff"/></Parameters>
    <Enabled value="true" id="d1e"/><State path="plugins/a b.vstpreset"/></Vst3Plugin>
   <ClapPlugin deviceID="org.test.echo" deviceName="Test Echo" deviceRole="audioFX" loaded="true" id="d2"><Enabled value="false" id="d2e"/><State path="plugins/echo.clap-preset"/></ClapPlugin>
   <Vst2Plugin deviceID="1234" deviceName="Old One" deviceRole="audioFX" id="d3"/>
   <Equalizer deviceName="EQ" deviceRole="audioFX" id="d4"><Band type="highPass" order="0"><Freq unit="hertz" value="80" id="f0"/><Q unit="linear" value="0.7" id="q0"/><Enabled value="true" id="e0"/></Band>
    <Band type="bell" order="1"><Freq unit="hertz" value="2000" id="f1"/><Gain unit="decibel" value="-4" id="g1"/><Q unit="linear" value="2" id="q1"/></Band></Equalizer>
   <Compressor deviceName="Comp" deviceRole="audioFX" id="d5"><Attack unit="seconds" value="0.01" id="at"/><Ratio unit="percent" value="75" id="ra"/><Release unit="seconds" value="0.2" id="re"/><Threshold unit="decibel" value="-20" id="th"/></Compressor>
  </Devices>
  <Mute value="false" id="mu1"/><Pan max="1" min="0" unit="normalized" value="0.25" id="pa1"/>
  <Sends><Send destination="cr" type="pre" id="s1"><Volume max="1" min="0" unit="linear" value="0.5" id="sv1"/></Send></Sends>
  <Volume max="2" min="0" unit="linear" value="0.8" id="v1"/></Channel></Track>
 <Track contentType="audio" loaded="true" id="t2" name="Loops"><Channel role="regular" destination="c1" id="c2"><Volume unit="decibel" value="-6" id="v2"/></Channel></Track>
 <Track contentType="audio" loaded="true" id="tr" name="Hall"><Channel role="effect" destination="m" id="cr"><Volume unit="linear" value="1" id="vr"/></Channel></Track>
 <Track contentType="audio notes" loaded="true" id="tm" name="Master"><Channel role="master" id="m"><Devices><Limiter deviceName="Lim" deviceRole="audioFX" id="d6"><Threshold unit="decibel" value="-1" id="lt"/></Limiter></Devices><Volume unit="linear" value="0.5" id="vm"/></Channel></Track>
</Structure>
<Arrangement id="ar"><Lanes timeUnit="beats" id="l0">
 <Lanes track="t1" id="l1"><Clips id="k1"><Clip time="4" duration="8" playStart="0" name="Phrase"><Lanes id="k1l">
    <Notes id="n1"><Note time="0" duration="2" channel="0" key="60" vel="0.8" rel="0.8"><Lanes timeUnit="beats" id="nl">
       <Points unit="semitones" id="np1"><Target expression="transpose"/><RealPoint time="0" value="0" interpolation="linear"/><RealPoint time="1" value="7" interpolation="linear"/></Points>
       <Points unit="normalized" id="np2"><Target expression="pressure"/><RealPoint time="0" value="0.2" interpolation="linear"/><RealPoint time="2" value="1" interpolation="linear"/></Points>
       <Points unit="normalized" id="np3"><Target expression="timbre"/><RealPoint time="0" value="0.5" interpolation="linear"/></Points></Lanes></Note>
      <Note time="4" duration="1" channel="0" key="64" vel="0.5" rel="0.5"/></Notes>
    <Points unit="normalized" id="cc64"><Target expression="channelController" channel="0" controller="64"/><RealPoint time="0" value="1" interpolation="hold"/><RealPoint time="2" value="0" interpolation="hold"/></Points></Lanes></Clip></Clips>
  <Points id="au1" unit="normalized"><Target parameter="cut"/><RealPoint time="0" value="0.1" interpolation="linear"/><RealPoint time="8" value="0.9" interpolation="linear"/></Points>
  <Points id="au2" unit="decibel"><Target parameter="th"/><RealPoint time="0" value="-10" interpolation="linear"/><RealPoint time="8" value="-30" interpolation="linear"/></Points></Lanes>
 <Lanes track="t2" timeUnit="seconds" id="l2"><Clips id="k2"><Clip time="1" duration="1" playStart="0.25" name="Straight" fadeTimeUnit="seconds" fadeInTime="0.1"><Audio channels="1" duration="1" sampleRate="44100" id="a1"><File path="audio/My Loop (1).wav"/></Audio></Clip>
   <Clip time="4" duration="2" contentTimeUnit="beats" playStart="0" name="Warped"><Lanes id="k2l"><Warps contentTimeUnit="seconds" timeUnit="beats" id="w1"><Audio algorithm="stretch" channels="1" duration="1" sampleRate="44100" id="a2"><File path="audio/My Loop (1).wav"/></Audio><Warp time="0" contentTime="0"/><Warp time="4" contentTime="1"/></Warps>
     <Points unit="linear" id="cg"><Target expression="gain"/><RealPoint time="0" value="0.5"/></Points><Points unit="semitones" id="ct"><Target expression="transpose"/><RealPoint time="0" value="3"/></Points></Lanes></Clip></Clips></Lanes>
 </Lanes>
 <Markers timeUnit="beats" id="mk"><Marker time="0" name="Intro"/><Marker time="8" name="Drop" color="#00ff00"/></Markers>
 <TempoAutomation unit="bpm" timeUnit="beats" id="ta"><Target parameter="tempo"/><RealPoint time="0" value="120" interpolation="hold"/><RealPoint time="64" value="90" interpolation="hold"/></TempoAutomation>
</Arrangement>
<Scenes><Scene id="sc1" name="Verse"><Lanes timeUnit="beats" id="sl1">
  <ClipSlot track="t1" hasStop="true" id="cs1"><Clip time="0" duration="4" playStart="0" loopStart="0" loopEnd="4" name="Riff"><Notes id="n2"><Note time="1" duration="1" key="48" vel="0.7"/></Notes></Clip></ClipSlot>
  <ClipSlot track="t2" hasStop="true" id="cs2"/></Lanes></Scene>
 <Scene id="sc2" name="Chorus"><Lanes timeUnit="beats" id="sl2"><ClipSlot track="t2" hasStop="true" id="cs3"><Clip time="0" duration="4" playStart="0" loopStart="0" loopEnd="4" name="Loop"><Warps contentTimeUnit="seconds" timeUnit="beats" id="w2"><Audio channels="1" duration="1" sampleRate="44100" id="a3"><File path="audio/My Loop (1).wav"/></Audio><Warp time="0" contentTime="0"/><Warp time="4" contentTime="1"/></Warps></Clip></ClipSlot></Lanes></Scene></Scenes>
</Project>)";
}

// names with spaces, as other programs give them: the app's own writer takes none, so they are put in afterwards
void write(const fs::path& to, const std::string& xml, const std::string& wav, const std::string& state) {
  fm::zip::Writer z;
  bool ok = z.add("metadata.xml", "<MetaData><Title>Test</Title></MetaData>", true) && z.add("project.xml", xml, true) && z.add("audio/My_Loop__1_.wav", wav, false);
  ok = ok && z.add("plugins/a_b.vstpreset", state, false) && z.add("plugins/echo.clap-preset", "ECHO", false);
  z.finish();
  std::string b = z.bytes();
  int named = 0;
  for (auto [plain, real] : {std::pair<std::string, std::string>{"audio/My_Loop__1_.wav", "audio/My Loop (1).wav"}, {"plugins/a_b.vstpreset", "plugins/a b.vstpreset"}})
    for (size_t i = 0; (i = b.find(plain, i)) != std::string::npos; ++named) b.replace(i, plain.size(), real);
  check(ok && named == 4, "a file as another program packs it");
  std::ofstream(to, std::ios::binary) << b;
}

// Bitwig writes a note's timbre as -1 .. 1, the middle 0; here it is 0 .. 1
void bitwigTimbre(const fs::path& to) {
  fm::zip::Writer z;
  z.add("project.xml", R"(<Project version="1.0"><Application name="Bitwig Studio" version="6.0"/>
<Structure><Track contentType="notes" name="Lead" id="t1"><Channel role="regular" id="c1"/></Track></Structure>
<Arrangement id="ar"><Lanes timeUnit="beats" id="l0"><Lanes track="t1" id="l1"><Clips id="k1"><Clip time="0" duration="4"><Notes id="n1"><Note time="0" duration="4" key="60">
<Lanes id="nl"><Points unit="linear" id="p1"><Target expression="timbre"/><RealPoint time="0" value="-1"/><RealPoint time="1" value="0"/><RealPoint time="2" value="1"/></Points></Lanes>
</Note></Notes></Clip></Clips></Lanes></Lanes></Arrangement></Project>)", true);
  z.finish();
  std::ofstream(to, std::ios::binary) << z.bytes();
  imports::Project p;
  std::string err;
  const bool ok = imports::readForeign(to.string(), p, err, false) && p.tracks.size() == 1 && p.tracks[0].clips.size() == 1 && p.tracks[0].clips[0].notes.size() == 1;
  const std::vector<imports::FPt> t = ok ? p.tracks[0].clips[0].notes[0].timbre : std::vector<imports::FPt>{};
  check(t.size() == 3 && nearly(t[0].v, 0) && nearly(t[1].v, 0.5) && nearly(t[2].v, 1), "Bitwig's timbre, its middle stays the middle " + err);
}

void secondsTempo(const fs::path& to) {
  const auto read = [&](const char* points, imports::Project& p) {
    fm::zip::Writer z;
    z.add("project.xml", std::string(R"(<Project><Transport><Tempo value="120"/></Transport>
<Arrangement timeUnit="seconds"><TempoAutomation>)") + points + R"(</TempoAutomation>
<Markers><Marker time="10" name="Change"/></Markers></Arrangement></Project>)", true);
    z.finish();
    std::ofstream(to, std::ios::binary) << z.bytes();
    std::string err;
    return imports::readForeign(to.string(), p, err, false);
  };
  imports::Project p;
  check(read(R"(<RealPoint time="10" value="180"/>)", p) && nearly(p.bpm, 120) &&
        p.tempo.size() == 1 && nearly(p.tempo[0].b, 20) && nearly(p.tempo[0].bpm, 180) &&
        p.markers.size() == 1 && nearly(p.markers[0].b, 20), "DAWproject holds 120 BPM before the first point at 10 seconds");
  check(read(R"(<RealPoint time="0" value="180"/>)", p) && nearly(p.bpm, 180) && p.tempo.empty() &&
        p.markers.size() == 1 && nearly(p.markers[0].b, 30), "a lone tempo point at zero sets the opening tempo");
}

const song::SlotClip* slotNamed(const song::Song& s, const std::string& track, const char* scene) {
  for (auto& sc : s.ses.scenes) if (sc.name == scene) return s.ses.slot(track, sc.id);
  return nullptr;
}

// everything of theProject(), in the song it became: the first time, and after a way out and in again
void look(const song::Song& s, const std::string& how) {
  auto ok = [&](bool c, const std::string& what) { check(c, how + ": " + what); };
  ok(s.tracks.size() == 3 && s.tracks[0].name == "Lead & Bass" && s.tracks[2].kind == "return", "three tracks, the return last");
  if (s.tracks.size() != 3) return;
  const song::Track &lead = s.tracks[0], &loops = s.tracks[1];
  ok(nearly(lead.vol, 0.8) && nearly(lead.pan, -0.5) && nearly(loops.vol, 0.501), "levels and pan");
  ok(loops.out == lead.id, "the loops play into the lead's channel");
  ok(lead.sends.size() == 1 && nearly(lead.sends[0].second, 0.5) && lead.sendPre.size() == 1, "the send, before the fader");
  ok(nearly(s.masterDb, -6.02 - song::headroomDb(), 0.02), "the Master's level, as loud as there " + std::to_string(s.masterDb));

  const Value T0 = s.trackValue(0);
  const auto devs = dev::devicesOfTrack(T0);
  std::string chain;
  const dev::DeviceState *syn = nullptr, *echo = nullptr, *eq = nullptr, *comp = nullptr;
  for (auto& d : devs) {
    chain += d.type + " ";
    if (d.type == "vst3" && d.inst) syn = &d;
    else if (d.type == "vst3") echo = &d;
    else if (d.type == "eq") eq = &d;
    else if (d.type == "comp") comp = &d;
  }
  ok(syn && echo && eq && comp, "plug-ins, EQ and compressor in the chain: " + chain);
  if (syn && echo && eq && comp) {
    ok(syn->s.at("path") == "/none/Test Synth.vst3" && echo->s.at("path") == "/none/Test Echo.clap" && !echo->on, "each plug-in is the one installed here, the switched off one is off");
    ok(!s.plugState(syn->s.at("key")).empty() && !s.plugState(echo->s.at("key")).empty(), "with their settings");
    ok(eq->bands.size() == 2 && eq->bands[0].t == "highpass" && nearly(eq->bands[1].f, 2000, 1) && nearly(eq->bands[1].g, -4) && nearly(eq->bands[1].q, 2), "the EQ's bands");
    ok(nearly(comp->v.at("ratio"), 4, 0.01) && nearly(comp->v.at("attack"), 10, 0.1) && nearly(comp->v.at("release"), 200, 1) && nearly(comp->v.at("threshold"), -20, 0.01), "the compressor's dials");
    const auto a = s.pauto.find("i:" + lead.id + ":p4294967291");
    ok(a != s.pauto.end() && a->second.size() == 2 && nearly(a->second[1].v, 0.9), "automation of the plug-in's knob");
    const auto b = s.pauto.find("f:" + lead.id + ":" + comp->id + ":threshold");
    const dev::ParamDef* q = dev::Catalog::get().fx("comp")->param("threshold");
    ok(b != s.pauto.end() && b->second.size() >= 2 && nearly(q->fromNorm(b->second.front().v), -10, 0.1) && nearly(q->fromNorm(b->second.back().v), -30, 0.1), "and of the compressor's threshold");
  }
  bool limiter = false;
  for (auto& d : dev::devicesOfTrack(s.value().get("masterTr"))) limiter = limiter || d.type == "limit";
  const std::string all = [&] { std::string js; fm::json::write(js, s.value()); return js; }();
  ok(limiter || all.find("\"type\":\"limit\"") != std::string::npos, "the Master's limiter");

  ok(lead.clips.size() == 1 && nearly(lead.clips[0].start, 4) && nearly(lead.clips[0].len, 8), "the phrase");
  if (lead.clips.size() == 1) {
    const Value c = T0.get("clips").at(0), n = c.get("notes").at(0), x = n.get("nex");
    ok(c.get("notes").size() == 2 && x.get("ps").size() == 2 && nearly(x.get("ps").at(1).at(0).num(), 0.5) && nearly(x.get("ps").at(1).at(1).num(), 7), "a note that slides a fifth");
    ok(x.get("pp").size() == 2 && nearly(x.get("pp").at(1).at(1).num(), 1) && x.get("pt").size() == 1, "its pressure and timbre");
    const Value cc = c.get("cc").get("64");
    ok(cc.size() == 2 && nearly(cc.at(0).get("v").num(), 1) && nearly(cc.at(1).get("b").num(), 2) && nearly(cc.at(1).get("v").num(), 0), "the pedal");
  }
  ok(loops.clips.size() == 2, "two recordings: " + std::to_string(loops.clips.size()));
  if (loops.clips.size() == 2) {
    const song::Clip &a = loops.clips[0], &b = loops.clips[1];
    ok(nearly(a.start, 2) && nearly(a.len, 2, 0.01) && nearly(a.off, 0.5, 0.01) && !a.warpOn && nearly(a.fi, 0.2, 0.01), "the one in seconds lies on its beats, at its own speed");
    ok(nearly(b.start, 8) && nearly(b.len, 4) && b.warpOn && b.warp.size() == 2 && nearly(b.warp[1].b, 4), "the warped one");
    ok(nearly(b.gain, -6.02, 0.02) && nearly(s.trackValue(1).get("clips").at(1).get("cd").get("st").num(), 3), "its gain and transpose");
    ok(a.buf == b.buf && s.audio.count(a.buf) && nearly(s.audio.at(a.buf).sr, 44100), "one sound for both");
  }
  ok(s.sections.size() == 2 && s.sections[1].name == "Drop" && nearly(s.sections[1].start, 8), "the sections");
  ok(s.value().get("tempo").size() == 1 && nearly(s.value().get("tempo").at(0).get("bpm").num(), 90), "the tempo change");
  const song::SlotClip *riff = slotNamed(s, lead.id, "Verse"), *loop = slotNamed(s, loops.id, "Chorus");
  ok(riff && riff->midi && riff->notes.size() == 1 && nearly(riff->len, 4), "the launcher's riff");
  ok(loop && !loop->midi && s.audio.count(loop->buf) && nearly(loop->len, 4), "and its loop");
}

int openAll(const std::string& dir) {
  int bad = 0;
  for (auto& e : fs::recursive_directory_iterator(fs::u8path(dir))) {
    if (!e.is_regular_file() || !imports::isDawproject(e.path().string())) continue;
    imports::Report rep;
    std::string err;
    auto s = imports::openForeign(e.path().string(), rep, err);
    bad += !s;
    std::printf("%s %s %s\n", s ? "ok  " : "FAIL", e.path().string().c_str(), s ? rep.app.c_str() : err.c_str());
    for (auto& l : rep.lines()) std::printf("     %s\n", l.c_str());
  }
  return bad ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
  std::string dir = "daw-out", many;
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--out")) dir = argv[i + 1];
    if (!std::strcmp(argv[i], "--files")) many = argv[i + 1];
  }
  if (!many.empty()) return openAll(many);
  const fs::path out = dir;
  fs::create_directories(out);
  somePlugins();
  alsfix::writeTone(out / "tone.wav", 1.0);
  const std::string wav = bytesOf(out / "tone.wav"), sound = std::string("SOUND\0PART", 10), file = (out / "other.dawproject").string();
  {
    std::string id, a, b;
    check(imports::readVstPreset(imports::vstPreset(kId, sound, "WINDOW"), id, a, b) && id == kId && a == sound && b == "WINDOW", "a plug-in's preset file goes in and out");
    check(!imports::readVstPreset("VST3 broken", id, a, b), "a broken one is refused");
  }
  write(out / "other.dawproject", theProject(), wav, imports::vstPreset(kId, sound, "WINDOW"));
  check(imports::isForeign(file) && imports::foreignKind(file) == "DAWproject", "the app knows the file by its name");

  bitwigTimbre(out / "bitwig.dawproject");
  secondsTempo(out / "seconds-tempo.dawproject");

  std::string err;
  imports::Project peek;
  check(imports::readForeign(file, peek, err, false) && peek.tracks.size() == 3 && peek.temp.empty(), "the Files tab lists its tracks without unpacking a sound " + err);
  imports::Report rep;
  auto s = imports::openForeign(file, rep, err);
  check(s != nullptr, "it opens " + err);
  if (!s) return 1;
  for (auto& l : rep.lines()) std::printf("     %s\n", l.c_str());
  check(says(rep.lines(), "VST2"), "the report names the VST2 plug-in's way out");
  look(*s, "opened");

  // out again
  std::vector<std::string> left;
  const std::string mine = (out / "mine.dawproject").string();
  check(rest::exportDawproject(*s, mine, err, &left) && !fs::exists(mine + ".part"), "it goes out again " + err);
  for (auto& l : left) std::printf("     left out: %s\n", l.c_str());
  {
    fm::zip::Reader z;
    std::string xml, preset, id, a, b, bytes = bytesOf(mine);
    check(z.open(bytes, err, true) && z.get("project.xml", 1 << 24, xml, err), "a ZIP with its project.xml");
    const size_t at = xml.find("<State path=\"");
    const std::string name = at == std::string::npos ? "" : xml.substr(at + 13, xml.find('"', at + 13) - at - 13);
    check(z.get(name, 1 << 20, preset, err) && imports::readVstPreset(preset, id, a, b) && id == kId && a == sound && b == "WINDOW", "the synth's settings are the ones that came in");
    check(xml.find("deviceID=\"01234567-89ab-cdef-0123-456789abcdef\"") != std::string::npos && xml.find("parameterID=\"-5\"") != std::string::npos, "its ids as other programs write them");
  }
  imports::Report rep2;
  auto back = imports::openForeign(mine, rep2, err);
  check(back != nullptr, "and opens again " + err);
  if (back) look(*back, "out and in");

  // with what each track sounds like
  files::WavInfo w;
  check(files::wavInfo((out / "tone.wav").string(), w) && nearly(w.secs, 1, 0.01) && w.rate == 44100 && w.channels >= 1, "a sound's length without reading it");
  check(!files::wavInfo(file, w), "a file that is no sound has none");
  rest::DawExtra extra;
  extra.stems.push_back({0, (out / "tone.wav").string(), 1, 44100, w.channels});
  const std::string full = (out / "finished.dawproject").string();
  left.clear();
  check(rest::exportDawproject(*s, full, err, &left, extra) && says(left, "Finished sound"), "with finished sound " + err);
  if (auto f = imports::openForeign(full, rep2, err)) {
    int group = -1, stem = -1;
    for (size_t i = 0; i < f->tracks.size(); ++i) {
      if (f->tracks[i].group && f->tracks[i].name == "Finished sound") group = (int)i;
      else if (group >= 0 && f->tracks[i].grp == f->tracks[(size_t)group].id) stem = (int)i;
    }
    check(stem >= 0 && f->tracks[(size_t)stem].clips.size() == 1 && f->tracks[0].mute && !f->tracks[(size_t)stem].mute, "its group plays, the track with the notes is muted");
  } else check(false, "opens again " + err);

  {  // stems from before the Master (Together's Send): built here, packed later by any thread, with the group's level
    rest::DawExtra e3;
    e3.beforeMaster = true;
    e3.stems.push_back({0, (out / "tone.wav").string(), 1, 44100, w.channels, 0.5, true});
    const rest::DawPack pack = rest::buildDawproject(*s, nullptr, e3);
    const std::string shared = (out / "shared.dawproject").string();
    check(rest::packDawproject(pack, shared, err) && rest::packDawproject(pack, shared, err), "stems of a render that was made already " + err);
    imports::Project q;
    const imports::FTrack* stem = nullptr;
    if (imports::readForeign(shared, q, err)) for (auto& t : q.tracks) if (t.parent >= 0 && q.tracks[(size_t)t.parent].name == "Finished sound") stem = &t;
    check(stem && nearly(stem->vol, 0.5, 1e-6) && stem->mute && nearly(q.masterVol, std::pow(10, s->masterDb / 20), 1e-3), "they have their group's level, the Master works on them");
    std::error_code ec;
    fs::remove_all(fs::u8path(q.temp), ec);
  }

  {  // a plug-in of a format DAWproject does not know (LV2)
    Value v;
    song::Song L;
    fm::json::read(R"({"bpm":120,"tracks":[{"id":"a","kind":"audio","name":"A","clips":[],"fx":[{"id":"x","type":"vst3","p":{"path":"/none/Odd.lv2","uid":"urn:odd","key":"k1","name":"Odd One"}}]}]})", v, err);
    left.clear();
    const std::string odd = (out / "odd.dawproject").string();
    check(L.openValue(v, "Odd") && rest::exportDawproject(L, odd, err, &left) && says(left, "Odd One"), "a plug-in of another format is named as left out " + err);
    imports::Project q;
    check(imports::readForeign(odd, q, err, false) && q.tracks.size() == 1 && q.tracks[0].devices.empty(), "and not written as something it is not");
  }

  // files that are none
  std::ofstream(out / "broken.dawproject", std::ios::binary) << "no zip";
  check(!imports::openForeign((out / "broken.dawproject").string(), rep2, err) && !err.empty(), "a broken file is refused with a reason: " + err);
  fm::zip::Writer z;
  z.add("project.xml", "<Project><Structure>", true);
  z.finish();
  std::ofstream(out / "cut.dawproject", std::ios::binary) << z.bytes();
  err.clear();
  check(!imports::openForeign((out / "cut.dawproject").string(), rep2, err) && !err.empty(), "a cut one too: " + err);
  size_t rests = 0;
  for (auto& e : fs::directory_iterator(fs::temp_directory_path())) rests += e.path().filename().string().rfind("fortuan-daw-", 0) == 0;
  check(rests == 0, "no unpacked sounds are left behind");

  std::printf("%d checks, %d failed\n", gChecks, gFails);
  return gFails ? 1 : 0;
}
