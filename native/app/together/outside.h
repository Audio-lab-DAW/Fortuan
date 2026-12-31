// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: other programs in the folder of a shared song (docs/native-ui/together.md, section 8). What goes out at Send for a
// friend without Fortuan, and what an Ableton Live Set or a DAWproject somebody saved there says about each track. Here: files and
// comparing, no app; any thread. The app's side is in outside.cpp too.
//   - No file is ever written over unless it lies there exactly as this computer wrote it: Drop::put takes the next free name.
//   - A set is read into Faces, one per track, that keep only what can be taken from it. What changed is the difference to the
//     face it had when it left Fortuan, or when it was last taken or left.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../model/value.h"
#include "imports/foreign.h"
#include "imports/unbuild.h"

namespace fn::together {

struct Face {               // a track of a set, or its tempo (key "song")
  std::string track;        // of the song; "" = a new one
  imports::Role role = imports::Role::Whole;
  std::string id;           // its number in the set
  int at = -1;              // its place in the set
  std::string name;
  std::string clips;        // a short name of everything that plays: the same for the same notes and recordings
  double vol = 1, pan = 0;
  bool mute = false, empty = true, group = false, midi = false;
  bool whole = false;       // one recording from the start to the end: a finished sound nobody cut
  std::string wav;          // its sound as Live exported it beside the set, "" = none
};
using Faces = std::map<std::string, Face>;  // by "t3", "t3:notes" (what its info text says), else "#<id>"
Faces facesOf(const imports::Project& p);
fm::Value facesValue(const Faces& f);
Faces readFaces(const fm::Value& v);

struct SetRead {
  std::string sha, program;  // "Ableton Live", "Bitwig Studio"
  bool ours = false;         // it lies there as a Fortuan wrote it
  Faces faces;
  std::set<std::string> uses;  // names of the sound files it plays
};
bool readSet(const std::string& path, SetRead& out, std::string& err);

struct Outside {            // one that lies in the folder
  std::string file;         // under the folder, with /
  std::string tag;          // size and time, as it was read
  std::string who;          // whose it is, as somebody said
  bool ours = false;
  Faces now, seen;          // seen: as it left Fortuan, with what was taken or left since
  std::set<std::string> uses;
  std::string name() const;  // "Mix 3"
};
std::vector<std::pair<std::string, std::string>> setsIn(const std::string& folder);  // file and tag
// what of `now` is otherwise than `was`, in the words the window uses: "notes", "mix", "mute", "name"
std::vector<std::string> otherIn(const Face& now, const Face& was);
size_t apart(const Faces& a, const Faces& b);  // how many tracks are not the same

// writes into the folder and remembers what it wrote (kept in this computer's settings)
class Drop {
 public:
  Drop(std::string folder, std::map<std::string, std::string> known) : fFolder(std::move(folder)), known(std::move(known)) {}
  bool ours(const std::string& rel);          // it is there, exactly as it was written here
  std::string place(const std::string& rel);  // this name, or the next free one: "Song 2.als"
  bool put(std::string& rel, const std::string& bytes);  // rel: the name it got
  bool wrote(const std::string& rel);         // somebody else's code wrote it just now
  std::string path(const std::string& rel) const { return fFolder + "/" + rel; }
  void drop(const std::string& rel);          // takes away one of ours

 private:
  std::string fFolder;

 public:
  std::map<std::string, std::string> known;   // file -> "tag sha"
};

}  // namespace fn::together
