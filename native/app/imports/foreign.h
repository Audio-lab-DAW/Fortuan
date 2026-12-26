// Fortuan Native: songs of other apps (Ilja, 26 Dec 2026). Every app's file is read into ONE neutral project (this file),
// and one builder turns that into a Fortuan song. A new app needs only a reader; a device of another app needs only a rule
// in translate.cpp. Nothing here knows Fortuan's song or one app's file.
//
//   file of another app --reader (als_read.cpp, ...)--> Project --build.cpp--> song value + sounds + Report
//
// Units: times in beats (quarter notes), levels as gains (1 = 0 dB), pan -1 .. 1, sounds as paths on this computer.
// A device keeps every number and text its file holds, under the names the file uses, so a rule reads what it needs and
// the rest is still there for a later, better rule.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fn::imports {

struct FNote {
  double s = 0, l = 0.25;  // beats inside the clip's content
  int p = 60;
  double v = 0.8;          // 0 .. 1
  bool mute = false;
  double chance = 1;       // 0 .. 1
};

struct FWarp { double sec = 0, beat = 0; };  // this second of the recording lies on this beat of the clip's content

struct FClip {
  std::string name;
  uint32_t color = 0;        // 0xAARRGGBB, 0 = the track's
  bool mute = false;
  double start = 0, len = 0; // in the song (a launcher clip: start 0)
  double off = 0;            // the content beat that plays at its start
  bool loop = false;         // the content from loopA to loopB goes round until the clip ends
  double loopA = 0, loopB = 0;
  int scene = -1;            // a clip of the launcher: its row; -1 = it lies in the arrangement
  bool midi = true;
  std::vector<FNote> notes;
  // a recording
  std::string file;          // where it is on this computer, "" = not found
  std::string fileName;      // its name, also when it was not found
  bool warped = false;       // false: it plays at its own speed, off and the loop count seconds of the first tempo
  std::string warpMode;      // Fortuan's ids: "" Smooth, beats, ton, tex, pitch, cx
  std::vector<FWarp> warp;
  double gain = 1;
  double pitch = 0;          // semitones
  double fi = 0, fo = 0;     // fades, beats
};

struct FPt { double b = 0, v = 0; bool hold = false; };  // v in the unit the file keeps for that knob

struct FAuto {
  std::string target;        // "vol", "pan", "send:<n>", "mute", or a device knob's id in the file
  std::vector<FPt> pts;
};

struct FDevice;
struct FChain {              // one chain of a rack: a drum pad, a layer
  std::string name;
  std::vector<FDevice> devices;
  double vol = 1, pan = 0;
  bool mute = false;
  int note = -1;             // a drum pad: the key that plays it
  int keyLo = 0, keyHi = 127;
};

struct FSample {             // a sound an instrument plays
  std::string file, fileName;
  int root = 60, keyLo = 0, keyHi = 127, velLo = 1, velHi = 127;
  double start = 0, end = 0; // frames; end 0 = the whole sound
  double frames = 0, rate = 0;
  double gain = 1, tune = 0; // tune in semitones
  bool loop = false;
};

struct FDevice {
  std::string kind;          // "ableton:Eq8": the app and the device's name in its file
  std::string name;          // as its owner sees it: "EQ Eight", or the name they gave it
  bool on = true;
  bool instrument = false, noteEffect = false;
  std::map<std::string, double> num;        // "Threshold", "Bands.0/ParameterA/Freq"
  std::map<std::string, std::string> text;  // values that are no numbers
  std::map<std::string, std::string> knob;  // a knob's id in the file -> its name in num (for automation)
  std::vector<FChain> chains;               // a rack
  std::vector<FSample> samples;
  // a plug-in
  std::string plugFormat;    // "vst3", "vst2", "au"
  std::string plugId;        // VST3: its class id as 32 hex digits
  std::string plugState;     // its settings as the file keeps them (raw bytes): the part that makes the sound
  std::string plugControl;   // and the part of its own window
  double value(const std::string& k, double def = 0) const { auto i = num.find(k); return i == num.end() ? def : i->second; }
  bool has(const std::string& k) const { return num.count(k) > 0; }
  std::string str(const std::string& k, const std::string& def = "") const { auto i = text.find(k); return i == text.end() ? def : i->second; }
};

struct FTrack {
  enum Kind { Midi, Audio, Group, Return } kind = Midi;
  std::string id;            // the file's own id
  std::string name;
  uint32_t color = 0;
  int parent = -1;           // the group it sits in: an index into Project::tracks
  double vol = 1, pan = 0;
  bool mute = false, solo = false;
  std::vector<double> sends; // a gain for each return, in the returns' order
  std::vector<FDevice> devices;
  std::vector<FClip> clips;
  std::vector<FAuto> autos;
};

struct FTempo { double b = 0, bpm = 120; bool ramp = false; };
struct FSig { double b = 0; int n = 4, d = 4; };
struct FMarker { double b = 0; std::string name; };
struct FScene { std::string name; double bpm = 0; };

struct Project {
  std::string app;           // "Ableton Live 12.2.7"
  std::string name, file, folder;
  double bpm = 120;
  int sigN = 4, sigD = 4;
  std::vector<FTempo> tempo; // changes after the start
  std::vector<FSig> sigs;
  std::vector<FMarker> markers;
  std::vector<FScene> scenes;
  std::vector<FTrack> tracks;   // as the app shows them, the returns last
  double masterVol = 1;
  std::vector<FDevice> masterDevices;
  std::vector<FAuto> masterAutos;
  bool loopOn = false;
  double loopA = 0, loopB = 0;
  std::vector<std::string> notes;  // what the reader could not read, in plain sentences
};

}  // namespace fn::imports
