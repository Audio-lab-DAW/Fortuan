// Fortuan Native: makes a changeable copy of a track's instrument (docs/native-ui/changeable-copies.md): which dials, in how many
// steps, which notes, how large it gets; records it through 421Thalamus, run after run, beside everything else; and puts it in the
// track's place. window.cpp is the window for it.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "devices/copy_def.h"
#include "value.h"

namespace fn {
class AppCore;
}
namespace fn::song {
class Song;
}

namespace fn::copies {

inline constexpr int kDials = 4, kVersions = 4, kSteps = 5, kMostSteps = 9, kMostNotes = 12;

struct Dial {
  dev::CopyDial d;         // def: where it stands now
  int steps = kSteps;
  double place(double v) const;   // 0..1
  double value(double at) const;
};
struct Version { std::string name; fm::Value inst; };  // another setting of the instrument
struct Plan {
  std::string track, name;
  SkColor color = 0;
  fm::Value inst;            // the instrument as it was when the plan was made
  std::string plug;          // a plug-in: its key
  std::string first;         // a plug-in: the settings to start from; empty = as it stands now
  std::map<std::string, double> at;  // a plug-in: where all its parameters stand then, 0..1; empty = as they are
  bool spare = false;        // a plug-in: the copy only goes along with the song, for where the plug-in is missing
  std::vector<Dial> dials;   // chosen
  std::vector<Version> versions;
  std::vector<int> notes;
  double held = 2.5, rel = 1.5;
  bool full = false;
};
struct Run { std::vector<double> at; double vel = .8; int version = 0; bool keeps = true; };  // version 0 = the sound as it is
std::vector<Run> runsOf(const Plan& p);
struct Size { double bytes = 0; int runs = 0, kept = 0; double seconds = 0; };  // seconds: of sound that is recorded
Size sizeOf(const Plan& p);
std::string sizeText(double bytes);  // "14 MB", "1.2 GB"

// every dial the instrument has, the ones worth keeping first: what a lane or a modulator moves, what a recipe for this plug-in
// names (recipes.inc), its main dials, then the rest
std::vector<Dial> dialsOf(const song::Song& s, int track);
bool canCopy(const song::Song& s, int track, std::string* why = nullptr);  // it has an instrument that plays notes, and notes
Plan planFor(const song::Song& s, int track, bool full);                   // with its first dials chosen

// records it. step(done 0..1, seconds left or -1); end("") = the track is frozen, else what went wrong, "stopped" after stop()
struct Work;
std::shared_ptr<Work> make(AppCore& app, Plan p, std::function<void(double, double)> step, std::function<void(std::string)> end);
void stop(AppCore& app, const std::shared_ptr<Work>& w);
bool busy();

void open(AppCore& app, int track);  // window.cpp: the window "Keep dials"
void openAll(AppCore& app);          // window.cpp: copies of every plug-in instrument, for a computer that lacks them
bool unfreeze(AppCore& app, int track);  // the real instrument back, a plug-in's dials too

// copies that rest beside plug-ins (song/copy_track.cpp). follow: where the plug-ins stand now, for them. stepIn: they play where
// the plug-in is missing, and make room where it is back; `fresh`: the song was just opened. What it did in words, "" = nothing
void follow(AppCore& app);
// leave.cpp: the song is about to go to somebody else. Asks once for each plug-in it holds a copy of; go: it may leave now
void leave(AppCore& app, std::function<void(bool go)> then);
std::string stepIn(AppCore& app, bool fresh);

}  // namespace fn::copies
