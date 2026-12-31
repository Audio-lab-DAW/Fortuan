// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the names of Artist Name Lab, for artists and for songs, without its window: the sections, the names that
// come with the app (res/names/names.txt and songs.txt, tools/native-app/make_names.py), what the user liked, what that says about their taste, and the
// words an AI gets to write more.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace fn::rest::names {

struct Section { const char *id, *name; unsigned color; bool funny; };
constexpr int kSections = 9;
extern const Section kSection[kSections];
extern const Section kSongSection[kSections];  // the kinds of song names
int sectionOf(const std::string& id);  // -1 = none

struct Name {
  int section = 0;
  std::string name, idea;
  std::vector<std::string> topics;  // of a song name: the moods it suits (kMoods)
  bool free = false;     // looked up: no artist had exactly this name
  bool written = false;  // by the user's own AI
};

// What a song feels like, as far as its tempo, key and words tell. Song names are ordered by it.
struct Feel {
  std::string group = "groove";    // psy, melody, heavy, groove or slow
  std::vector<std::string> moods;  // fast, slow, dark, bright, trippy ...
  bool operator==(const Feel&) const = default;
};
// words: everything written in the song (tags, track names). minor: 1 minor, 0 major, -1 nobody said
Feel feelOf(double bpm, int minor, const std::string& words);
const char* groupName(const std::string& group);

struct Bank {
  bool songs = false;  // names for songs, not for artists
  Feel feel;           // of the open song
  std::vector<Name> all;
  std::map<std::string, char> marks;  // by name: 'l' liked, 'n' not for me
  std::vector<std::string> order;     // the marks, oldest first

  static Bank builtIn(bool songs = false);
  const Section& sec(int i) const { return songs ? kSongSection[i] : kSection[i]; }
  int sectionId(const std::string& id) const;  // -1 = none
  bool add(Name n);                   // false: there already, or not one that can be shown
  int find(const std::string& name) const;
  char mark(const std::string& name) const;
  void setMark(const std::string& name, char m);  // 0 takes it away
  int liked() const;

  // one line per thing, for the settings
  std::string marksText() const;
  void readMarks(const std::string& s);
  std::string writtenText() const;
  void readWritten(const std::string& s);

  // Taste: every name has a few traits (its section, how many words, what it is about); each gets a weight from the marks.
  void learn();
  double score(const Name& n) const;
  // the names of a section (-1 = all) best first, without the ones marked 'n'; the same section seldom twice in a row.
  // seed: names nobody marked yet come in another order each time
  std::vector<int> sorted(int section, unsigned seed) const;

  std::string brief(const std::string& about, int section, int count) const;  // what the AI is asked
  std::vector<Name> readAnswer(const std::string& text) const;                // its lines, only what can be used

 private:
  double fits(const Name& n) const;  // how well it suits the song's feel
  Name readLine(const std::string& line) const;
  std::map<std::string, double> fW, fFit;  // fFit: res/names/song_fit.txt or name_fit.txt, what the picks on the rating page taught
  double fBase = 0;
};
std::vector<std::string> traits(const Name& n, bool song = false);

}  // namespace fn::rest::names
