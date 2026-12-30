// Fortuan Native: the names of Artist Name Lab, without its window: the sections, the names that come with the app
// (res/names/names.txt, tools/native-app/make_names.py), what the user liked, what that says about their taste, and the
// words an AI gets to write more.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace fn::rest::names {

struct Section { const char *id, *name; unsigned color; bool funny; };
constexpr int kSections = 9;
extern const Section kSection[kSections];
int sectionOf(const std::string& id);  // -1 = none

struct Name {
  int section = 0;
  std::string name, idea;
  std::vector<std::string> topics;
  bool free = false;     // looked up: no artist had exactly this name
  bool written = false;  // by the user's own AI
};

struct Bank {
  std::vector<Name> all;
  std::map<std::string, char> marks;  // by name: 'l' liked, 'n' not for me
  std::vector<std::string> order;     // the marks, oldest first

  static Bank builtIn();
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
  std::map<std::string, double> fW;
  double fBase = 0;
};
std::vector<std::string> traits(const Name& n);

}  // namespace fn::rest::names
