// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a neutral project (foreign.h) as a Fortuan song. Nothing here knows which app the project came from.
//   build()     the song value, the recordings to add, the sounds of its instruments, what the report says
//   makeSong()  that as an open song: the sounds are read and stored inside it, as in every Fortuan song
//   openForeign() / toSongFile()  a file of another app in one call (the readers are picked by the file's name)
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "imports/foreign.h"
#include "imports/translate.h"
#include "value.h"

namespace fn::song {
class Song;
}

namespace fn::imports {

struct AudioAsk {
  int track = 0;
  std::string file, name;
  double start = 0, len = 4, off = 0, fi = 0, fo = 0, gainDb = 0;
  al::FadeS fiS, foS;  // the shapes of the fades
  bool mute = false, warped = false;
  std::string mode;
  std::vector<FWarp> warp;
  uint32_t color = 0;
  double pitch = 0;    // semitones, at the same speed
  std::string scene;   // the launcher's scene it goes into, "" = the arrangement
  bool once = false;   // there: it plays once
};

struct Built {
  fm::Value song;
  std::vector<AudioAsk> audio;
  std::vector<std::pair<int, Sound>> sounds;                      // the track, and the sound one of its devices plays
  std::vector<std::pair<std::string, std::string>> plugStates;    // a plug-in's key, its settings (raw bytes)
  Report report;
};

// a track's id in the song: the same each time the file is read, so a list of its tracks (the Files tab) names the same tracks
std::string trackId(int index);
bool build(const Project& p, Built& out, std::string& err);
std::unique_ptr<song::Song> makeSong(Built& b, const std::string& name, std::string& err);

bool isForeign(const std::string& path);          // a file of another app this build can read
std::string foreignApp(const std::string& path);  // "Ableton Live", "" = none
std::string foreignKind(const std::string& path); // "Ableton Live Set": what such a file is called
bool readForeign(const std::string& path, Project& out, std::string& err, bool deep = true);
std::unique_ptr<song::Song> openForeign(const std::string& path, Report& rep, std::string& err);
// the same song as a .421 in the temp folder, made once for each state of the file; "" + err = it could not
std::string toSongFile(const std::string& path, std::string& err, Report* rep = nullptr);

}  // namespace fn::imports
