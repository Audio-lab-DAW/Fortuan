// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the folder several people share for one song (docs/native-ui/together.md, section 2 and 3). A sync program of
// theirs carries it. "<Song> Together/Fortuan/" holds together.json (which song), people/<person>.json (all one person has now;
// only that computer writes it) and pieces/<sha256> (parts and sounds: written once, never changed). So no two computers ever
// write one file, and whatever else lies there (conflict copies, half files) is left alone and never read.
// Every call blocks: one worker at a time.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "cloud/place.h"
#include "together/parts.h"

namespace fn::together {

using cloud::Answer;

struct SongInfo {
  std::string song, name, by;  // song: 10 signs
  bool newer = false;          // made by a newer Fortuan
};

struct Look {
  Answer answer;
  std::vector<Person> came;    // whole files that are new since the last look; all their pieces are there
  int waiting = 0;             // pieces somebody names that are not there yet, or not right yet
  int halves = 0;              // people whose file is not whole yet
  bool newer = false;          // somebody works on it with a newer Fortuan
  int64_t mySeq = 0;           // of the file that has this computer's id, 0 = none
  std::set<std::string> missing;  // of my own pieces, those that are not in the folder
};

class Share {
 public:
  explicit Share(std::string folder);  // "<shared>/<Song> Together"
  const std::string& folder() const { return fFolder; }
  static std::string find(const std::string& picked);  // the folder of a song in what somebody picked (itself, or its only one); "" = none
  static std::string freshName(const std::string& shared, const std::string& song);  // "<Song> Together", " 2" when that is taken

  Answer info(SongInfo& out);
  Answer start(const SongInfo& s);  // together.json and Read Me.txt, once
  // known: the seq of each person that was taken in already (a file is given out once)
  Look look(const std::string& song, const std::string& me, const std::map<std::string, int64_t>& known, double now);
  bool has(const std::string& piece) { return right(piece); }  // there, and whole (each is read once)
  Answer put(const std::string& data, std::string& piece);  // piece: its name; nothing is written when it is there and right
  Answer get(const std::string& piece, std::string& data);  // Missing when it is not the right one either
  Answer write(const Person& p);                             // the last thing of a Send
  fm::Value notes() const;                                   // what is known of the pieces, for the next start
  void takeNotes(const fm::Value& v);

 private:
  bool right(const std::string& piece);  // there, and it is what its name says
  std::string fFolder;
  std::unique_ptr<cloud::Place> fP;
  std::map<std::string, std::string> fTags;             // person -> tag of the file as it was read
  std::map<std::string, Person> fPeople;                // as they lie in the folder
  std::set<std::string> fHalf;                          // files that could not be read
  bool fNewer = false;
  std::map<std::string, std::string> fThere, fGood;     // piece -> tag; good: read, and right
  std::map<std::string, double> fIdle;                  // pieces nobody names, since when this computer sees that
};

}  // namespace fn::together
