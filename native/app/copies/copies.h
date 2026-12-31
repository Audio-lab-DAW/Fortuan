// Fortuan Native: makes a changeable copy of a track's instrument (docs/native-ui/changeable-copies.md): which dials, in how many
// steps, which notes, how large it gets; records it through 421Thalamus, run after run, beside everything else; and puts it in the
// track's place. window.cpp is the window for it.
#pragma once
#include <functional>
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

inline constexpr int kDials = 8, kStartDials = 4, kVersions = 4, kSteps = 5, kMostSteps = 9, kMostNotes = 12;
// the whole keyboard: a recording every few keys from kLow to kHigh, further where the track plays further, each in several
// strengths of touch. How closely (Plan::detail) decides how large the copy gets
inline constexpr int kLow = 24, kHigh = 96;
struct Detail { const char* name; int every, touches; };
inline constexpr Detail kDetails[] = {{"Light", 6, 2}, {"Standard", 4, 4}, {"Fine", 3, 6}, {"Every key", 1, 8}};
inline constexpr int kDetailCount = 4, kStandard = 1;  // Standard is the recommended one

struct Dial {
  dev::CopyDial d;         // def: where it stands now
  int steps = kSteps;
  double place(double v) const;   // 0..1
  double value(double at) const;
};
struct Version { std::string name; fm::Value inst; std::vector<double> at; };  // another setting of the instrument; at: where its dials stand, 0..1
struct Plan {
  std::string track, name;
  SkColor color = 0;
  fm::Value inst;            // the instrument as it was when the plan was made
  std::string plug;          // a plug-in: its key
  std::vector<Dial> dials;   // chosen
  std::vector<Version> versions;
  std::vector<int> notes;
  double held = 2.5, rel = 1.5;
  bool full = false;
  bool whole = false;        // to be played anywhere: the whole keyboard
  int detail = kStandard;    // of kDetails, for the whole keyboard
};
struct Run { std::vector<double> at; double vel = .8; int version = 0; bool keeps = true; };  // version 0 = the sound as it is
std::vector<Run> runsOf(const Plan& p);
struct Size { double bytes = 0; int runs = 0, kept = 0; double seconds = 0; };  // seconds: of sound that is recorded
Size sizeOf(const Plan& p);
std::string sizeText(double bytes);  // "14 MB", "1.2 GB"

// every dial the instrument has, the ones worth keeping first: what a lane or a modulator moves, what a recipe for this plug-in
// names (recipes.inc), its main dials, then the rest
std::vector<Dial> dialsOf(const song::Song& s, int track);
bool canCopy(const song::Song& s, int track, std::string* why = nullptr);  // it has an instrument that plays notes
bool hasNotes(const song::Song& s, int track);                              // notes to record; without them only the whole keyboard
Plan planFor(const song::Song& s, int track, bool full, bool whole = false);  // with its first dials chosen
std::vector<int> notesOf(const song::Song& s, int track, bool whole, int detail = kStandard);

// records it. step(done 0..1, seconds left or -1); end("") = the track is frozen, else what went wrong, "stopped" after stop()
struct Work;
std::shared_ptr<Work> make(AppCore& app, Plan p, std::function<void(double, double)> step, std::function<void(std::string)> end);
void stop(AppCore& app, const std::shared_ptr<Work>& w);
bool busy();
// several in one go, one after the other; it goes on when the window is closed. step(which of them, done, seconds left);
// end(how many froze, what went wrong first: "" nothing, "stopped" after stop())
struct Batch;
std::shared_ptr<Batch> makeAll(AppCore& app, std::vector<Plan> plans, std::function<void(int, double, double)> step, std::function<void(int, std::string)> end);
void stop(AppCore& app, const std::shared_ptr<Batch>& b);
std::vector<int> plugTracks(const song::Song& s);  // the tracks with a plug-in instrument that can be frozen

void open(AppCore& app, int track);  // window.cpp: the window "Keep dials"
bool unfreeze(AppCore& app, int track);  // the real instrument back, a plug-in's dials too

}  // namespace fn::copies
