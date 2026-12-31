// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a song as another program gets it: the reverse of build.h. A song becomes a neutral project (foreign.h) that a
// writer (als_write.h) puts into a file. Other programs have none of Fortuan's devices, so:
//   - a track without devices goes as itself: its notes, or its recordings
//   - any other track goes as two: "<Name>" plays its finished sound as one clip that is not warped, and "<Name> notes" (MIDI,
//     no instrument) or "<Name> dry" (its recordings, muted) hold what it was made from
//   - a return goes as its finished sound; groups go as groups, with their level
// Each track's info text says which track of the song it is, so a set that comes back is understood (together/outside.cpp).
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "imports/foreign.h"
#include "song/song.h"

namespace fn::files {
struct Pcm;
}

namespace fn::imports {

// what a track of a set is to a track of the song
enum class Role { Whole, Sound, Notes, Dry };
struct Tag { std::string track; Role role = Role::Whole; };
std::string infoText(const Tag& l);                 // "fortuan:t3", "fortuan:t3:notes"
bool readInfo(const std::string& info, Tag& l);     // finds it in a text somebody wrote more into

struct Finished { std::string file; double secs = 0; };  // a WAV file, level and pan in it (it may be written later than the project)
struct GoingOut {
  std::map<std::string, Finished> sounds;            // of a track or a return
  std::function<std::string(const std::string& buf)> recording;  // where a recording lies for the other program; null = the song's own copy
};
struct Unbuilt {
  Project project;
  std::vector<Tag> tags;                           // for each track of the project
  std::vector<std::string> left;                     // what stays behind, one plain sentence each
};
bool goesAsItself(const song::Song& s, int track);   // nothing of its sound is made by Fortuan alone
Unbuilt unbuild(const song::Song& s, const GoingOut& how);
std::set<std::string> recordingsFor(const song::Song& s);  // the recordings the set refers to
std::vector<std::string> soundsFor(const song::Song& s);   // tracks that need their finished sound
std::vector<std::string> returnsFor(const song::Song& s);  // returns something is sent to
std::string recordingName(const song::Song& s, const std::string& buf);  // "Take 2 a1b2c3.wav": its clip's name, then its id

// What makes of a track's sound before its fader what goes to the group or the Master: volume, pan, VCA and their lanes. It
// holds no part of the song, so any thread can use it
struct Level {
  int law = 0; double lawK = 1, lawMid = 1;  // the pan law of the program the song came from (al::PanLaw), 0 = Fortuan's own
  std::string track;                                 // "" = nothing to do
  double vol = 1, vca = 1, pan = 0, panL = -1, panR = 1;
  bool split = false;
  std::vector<song::Pt> volLane, panLane;            // empty = none
  std::shared_ptr<const song::TempoMap> tempo;
  std::string key() const;                           // the same for the same level
};
Level levelOf(const song::Song& s, const std::string& track);
void applyLevel(const Level& l, files::Pcm& sound);
// the engine's scene in which only this return is heard, with everything that is sent to it, before the Master
std::string returnScene(const song::Song& s, double rate, const std::string& audioDir, const std::string& ret);

}  // namespace fn::imports
