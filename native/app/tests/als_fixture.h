// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native tests: a small Ableton Live Set written the way Live 12 writes one (gzip of XML), with a recording beside it.
// Used by imports_test (every part of it) and places_test (the Files tab).
#pragma once
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#include "zip.h"

namespace alsfix {
namespace fs = std::filesystem;

inline void put32(std::string& o, uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back((char)(v >> (8 * i))); }
inline void put16(std::string& o, uint32_t v) { o.push_back((char)v); o.push_back((char)(v >> 8)); }

// one second of a 220 Hz tone, 16 bit, mono, 44.1 kHz
inline void writeTone(const fs::path& p, double seconds) {
  const int rate = 44100, n = (int)(rate * seconds);
  std::string d;
  d += "RIFF"; put32(d, 36 + n * 2); d += "WAVEfmt "; put32(d, 16); put16(d, 1); put16(d, 1); put32(d, rate); put32(d, rate * 2); put16(d, 2); put16(d, 16);
  d += "data"; put32(d, n * 2);
  for (int i = 0; i < n; ++i) put16(d, (uint16_t)(int16_t)(12000 * std::sin(6.283185307 * 220 * i / rate)));
  std::ofstream(p, std::ios::binary).write(d.data(), (std::streamsize)d.size());
}
inline void writeGzip(const fs::path& p, const std::string& text) {
  std::string body, o("\x1f\x8b\x08", 3);
  fm::zip::deflateRaw(text, body);
  o.append(7, '\0');
  o += body;
  put32(o, fm::zip::crc32(text.data(), text.size()));
  put32(o, (uint32_t)text.size());
  std::ofstream(p, std::ios::binary).write(o.data(), (std::streamsize)o.size());
}

inline std::string knob(const char* name, const std::string& value, int id) {
  return std::string("<") + name + "><Manual Value=\"" + value + "\"/><AutomationTarget Id=\"" + std::to_string(id) + "\"/></" + name + ">";
}
inline std::string val(const char* name, const std::string& value) { return std::string("<") + name + " Value=\"" + value + "\"/>"; }
inline std::string mixer(double vol, double pan, int id, const std::string& send, const std::string& more = "") {
  return "<Mixer>" + knob("Volume", std::to_string(vol), id) + knob("Pan", std::to_string(pan), id + 1) + knob("Speaker", "true", id + 2) +
         "<Sends><TrackSendHolder Id=\"0\">" + knob("Send", send, id + 3) + "</TrackSendHolder></Sends>" + more + "</Mixer>";
}
inline std::string names(const char* n) { return std::string("<Name>") + val("EffectiveName", n) + val("UserName", n) + "</Name>"; }

// the set: a MIDI track (notes in a looped clip, EQ Eight, Compressor, a device Fortuan does not have, volume automation),
// a recording on an audio track inside a group, a return with a Reverb, two locators, a tempo change, 3/4 from bar 9
inline std::string theSet(const std::string& wav) {
  std::string x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Ableton MajorVersion=\"5\" MinorVersion=\"12.0_12203\" Creator=\"Ableton Live 12.2.7\">\n<LiveSet>\n<Tracks>\n";
  // 1: MIDI
  x += "<MidiTrack Id=\"8\">" + names("Keys") + val("Color", "14") + val("TrackGroupId", "-1");
  x += "<DeviceChain>" + mixer(0.5, -0.25, 100, "0.5");
  x += "<MainSequencer><ClipTimeable><ArrangerAutomation><Events>";
  x += "<MidiClip Id=\"0\" Time=\"4\">" + val("CurrentStart", "4") + val("CurrentEnd", "12") + "<Loop>" + val("LoopStart", "0") + val("LoopEnd", "4") +
       val("StartRelative", "0") + val("LoopOn", "true") + "</Loop>" + val("Name", "Riff") + val("Color", "3") + val("Disabled", "false");
  x += "<Notes><KeyTracks>";
  x += "<KeyTrack Id=\"0\"><Notes><MidiNoteEvent Time=\"0\" Duration=\"1\" Velocity=\"100\" IsEnabled=\"true\" NoteId=\"1\"/>"
       "<MidiNoteEvent Time=\"2\" Duration=\"0.5\" Velocity=\"64\" IsEnabled=\"true\" NoteId=\"2\"/></Notes>" + val("MidiKey", "60") + "</KeyTrack>";
  x += "<KeyTrack Id=\"1\"><Notes><MidiNoteEvent Time=\"1\" Duration=\"1\" Velocity=\"127\" IsEnabled=\"true\" NoteId=\"3\"/>"
       "<MidiNoteEvent Time=\"3\" Duration=\"1\" Velocity=\"90\" IsEnabled=\"false\" NoteId=\"4\"/></Notes>" + val("MidiKey", "67") + "</KeyTrack>";
  x += "</KeyTracks></Notes></MidiClip>";
  x += "</Events></ArrangerAutomation></ClipTimeable><ClipSlotList/></MainSequencer>";
  x += "<DeviceChain><Devices>";
  // EQ Eight: band 1 a bell at 1 kHz, +6 dB, Q 2; band 2 off
  x += "<Eq8 Id=\"0\">" + knob("On", "true", 200) + knob("GlobalGain", "-3", 201) + knob("Scale", "1", 202);
  x += "<Bands.0><ParameterA>" + knob("IsOn", "true", 203) + knob("Mode", "3", 204) + knob("Freq", "1000", 205) + knob("Gain", "6", 206) + knob("Q", "2", 207) + "</ParameterA></Bands.0>";
  x += "<Bands.1><ParameterA>" + knob("IsOn", "false", 208) + knob("Mode", "3", 209) + knob("Freq", "300", 210) + knob("Gain", "0", 211) + knob("Q", "0.71", 212) + "</ParameterA></Bands.1>";
  x += "</Eq8>";
  // Compressor: threshold -12 dB (as gain 0.2512), 4:1, attack 10 ms, release 100 ms, half wet
  x += "<Compressor2 Id=\"1\">" + knob("On", "true", 220) + knob("Threshold", "0.2511886", 221) + knob("Ratio", "4", 222) + knob("Attack", "10", 223) +
       knob("Release", "100", 224) + knob("Gain", "0", 225) + knob("DryWet", "0.5", 226) + knob("Knee", "6", 227) + knob("Model", "0", 228) + "</Compressor2>";
  x += "<Corpus Id=\"2\">" + knob("On", "true", 230) + knob("Decay", "0.5", 231) + "</Corpus>";
  x += "</Devices></DeviceChain></DeviceChain>";
  // volume: 0.5 until beat 8, then to 1 at beat 16
  x += "<AutomationEnvelopes><Envelopes><AutomationEnvelope Id=\"0\"><EnvelopeTarget>" + val("PointeeId", "100") + "</EnvelopeTarget><Automation><Events>"
       "<FloatEvent Id=\"0\" Time=\"-63072000\" Value=\"0.5\"/><FloatEvent Id=\"1\" Time=\"8\" Value=\"0.5\"/><FloatEvent Id=\"2\" Time=\"16\" Value=\"1\"/>"
       "</Events></Automation></AutomationEnvelope></Envelopes></AutomationEnvelopes>";
  x += "</MidiTrack>\n";
  // 2: a group, 3: a recording inside it
  x += "<GroupTrack Id=\"9\">" + names("Band") + val("Color", "20") + val("TrackGroupId", "-1") + "<DeviceChain>" + mixer(1, 0, 110, "0.0003162277571") +
       "<DeviceChain><Devices/></DeviceChain></DeviceChain></GroupTrack>\n";
  x += "<AudioTrack Id=\"10\">" + names("Tone") + val("Color", "30") + val("TrackGroupId", "9");
  x += "<DeviceChain>" + mixer(1, 0.5, 120, "0.0003162277571");
  x += "<MainSequencer><Sample><ArrangerAutomation><Events>";
  // warped: the file's second 0 on beat 0, second 1 on beat 4 (so it plays at half the speed of 120 bpm); from beat 1 of it
  x += "<AudioClip Id=\"0\" Time=\"8\">" + val("CurrentStart", "8") + val("CurrentEnd", "11") + "<Loop>" + val("LoopStart", "1") + val("LoopEnd", "4") +
       val("StartRelative", "0") + val("LoopOn", "false") + "</Loop>" + val("Name", "Tone take") + val("Color", "5") + val("Disabled", "false");
  x += "<SampleRef><FileRef>" + val("RelativePathType", "3") + val("RelativePath", "Samples/Imported/" + wav) + val("Path", "/nowhere/else/" + wav) + "</FileRef></SampleRef>";
  x += val("IsWarped", "true") + val("WarpMode", "4") + val("SampleVolume", "0.5") + val("PitchCoarse", "0") + val("PitchFine", "0");
  x += "<WarpMarkers><WarpMarker Id=\"0\" SecTime=\"0\" BeatTime=\"0\"/><WarpMarker Id=\"1\" SecTime=\"1\" BeatTime=\"4\"/></WarpMarkers>";
  x += "<Fades>" + val("FadeInLength", "0.5") + val("FadeOutLength", "0") + "</Fades></AudioClip>";
  // a recording that is not there any more
  x += "<AudioClip Id=\"1\" Time=\"16\">" + val("CurrentStart", "16") + val("CurrentEnd", "20") + "<Loop>" + val("LoopStart", "0") + val("LoopEnd", "4") +
       val("StartRelative", "0") + val("LoopOn", "false") + "</Loop>" + val("Name", "Gone") + val("Color", "5") + val("Disabled", "false") +
       "<SampleRef><FileRef>" + val("RelativePath", "Samples/Imported/gone.wav") + val("Path", "/nowhere/gone.wav") + "</FileRef></SampleRef>" + val("IsWarped", "true") +
       val("WarpMode", "0") + "</AudioClip>";
  x += "</Events></ArrangerAutomation></Sample><ClipSlotList/></MainSequencer><DeviceChain><Devices/></DeviceChain></DeviceChain></AudioTrack>\n";
  // the return
  x += "<ReturnTrack Id=\"11\">" + names("A-Reverb") + val("Color", "40") + val("TrackGroupId", "-1") + "<DeviceChain>" + mixer(0.7, 0, 130, "0.0003162277571") +
       "<DeviceChain><Devices><Reverb Id=\"0\">" + knob("On", "true", 240) + knob("DecayTime", "2500", 241) + knob("PreDelay", "20", 242) + knob("DryWet", "1", 243) +
       "</Reverb></Devices></DeviceChain></DeviceChain></ReturnTrack>\n";
  x += "</Tracks>\n";
  // the master: 120 bpm, 100 from beat 16; 4/4, 3/4 from beat 32
  x += "<MainTrack>" + names("Main") + "<DeviceChain><Mixer>" + knob("Volume", "1", 300) + knob("Pan", "0", 301) + knob("Tempo", "120", 302) + knob("TimeSignature", "201", 303) +
       "</Mixer><DeviceChain><Devices/></DeviceChain></DeviceChain>";
  x += "<AutomationEnvelopes><Envelopes>"
       "<AutomationEnvelope Id=\"0\"><EnvelopeTarget>" + val("PointeeId", "302") + "</EnvelopeTarget><Automation><Events>"
       "<FloatEvent Id=\"0\" Time=\"-63072000\" Value=\"120\"/><FloatEvent Id=\"1\" Time=\"16\" Value=\"120\"/><FloatEvent Id=\"2\" Time=\"16\" Value=\"100\"/>"
       "</Events></Automation></AutomationEnvelope>"
       "<AutomationEnvelope Id=\"1\"><EnvelopeTarget>" + val("PointeeId", "303") + "</EnvelopeTarget><Automation><Events>"
       "<EnumEvent Id=\"0\" Time=\"-63072000\" Value=\"201\"/><EnumEvent Id=\"1\" Time=\"32\" Value=\"200\"/>"
       "</Events></Automation></AutomationEnvelope></Envelopes></AutomationEnvelopes></MainTrack>\n";
  x += "<Locators><Locators><Locator Id=\"0\">" + val("Time", "8") + val("Name", "Verse") + "</Locator><Locator Id=\"1\">" + val("Time", "0") + val("Name", "Intro") +
       "</Locator></Locators></Locators>\n";
  x += "<Transport>" + val("LoopOn", "false") + val("LoopStart", "8") + val("LoopLength", "16") + "</Transport>\n";
  x += "</LiveSet>\n</Ableton>\n";
  return x;
}

// a project folder as Live keeps one: "<dir>/test set.als" and Samples/Imported/tone.wav; the set's path
inline std::string project(const fs::path& dir) {
  fs::create_directories(dir / "Samples" / "Imported");
  writeTone(dir / "Samples" / "Imported" / "tone.wav", 1.0);
  const std::string file = (dir / "test set.als").string();
  writeGzip(file, theSet("tone.wav"));
  return file;
}
}  // namespace alsfix
