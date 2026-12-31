// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: Vocal's real voices, line by line (28 Dec 2026, wave 2 of the vocals). A network (network.h) sings the lines of the lead, the
// doubles and the harmonies one after the other. A line never sung before is silent until it is there; one that was edited goes on in its last
// version until then. Nothing else stands in for it (Ilja, 29 Dec 2026: no robot voice where a real one is meant).
//
//   dress()   called while a scene is made (song/song.h, setSungLines): the lines of one Vocal that are finished lie on the engine's shelf
//             (engine/core/sung_shelf.h), and the scene gets their name. For the song that plays it also notes what is still to sing.
//   wake()    sings: the line edited last first, then the others from the playhead on. What nobody wants any more is stopped.
//
// A line whose pitch someone changed (shape.h) is sung in two steps: freely, as if nothing was changed, and then again along the pitch that
// was measured in it, with the changes on top. Only the changed stretch of the second is used (graft.h).
//
// Finished lines are kept in a folder by what they are (words, notes, lengths, singer, take, network), so nothing is sung twice, also not
// after opening the song again. A hidden view: its wake-ups are its only clock, and with nothing to do it has none.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../engine/core/sung_shelf.h"
#include "core/ui/view.h"
#include "singer/network.h"
#include "song/tempo.h"
#include "value.h"

namespace fn::singer {

class Keeper : public ui::View {
 public:
  struct Host {                          // what it needs to know from the app
    std::function<double()> beat;        // where the playhead is
    std::function<bool()> playing;
    std::function<bool()> waits;         // recording, saving energy: nothing is sung now
    std::function<std::string()> why;    // of waits(): "power" ..., for the text
    std::function<void()> changed;       // a line is there: the engine gets the song again
    std::function<void()> shows;         // state() says something else
  };
  Keeper(std::unique_ptr<Network> net, std::string folder, Host host);
  ~Keeper() override;

  std::string dress(const std::string& track, const fm::Value& inst, const song::TempoMap& tempo, bool live);  // the name for "vn"; "" = the robot effect, or no words
  void liveDone();                       // a scene of the playing song is complete: tracks that were not in it have nothing to sing
  void look();                           // something changed that it may wait for (Stop, power, a download)
  void letGo();                          // the network's file goes away
  void quit();                           // the app ends: nobody is called any more

  struct State {
    int lines = 0, ready = 0, failed = 0, renewing = 0;  // renewing: not ready, but the last version is heard; what is left is silent
    bool singing = false, missing = false;               // missing: the network has to be downloaded first
    std::string waits, broken;
  };  // of one Vocal, or of all of them ("")
  State state(const std::string& track = "") const;
  std::string exportNote() const;        // "" = every line is there
  enum class Is { None, Waiting, Singing, Ready, Failed };
  Is lineIs(const std::string& track, double beat) const;  // the lead's line at this song beat
  bool renews(const std::string& track, double beat) const;  // and whether its last version is heard meanwhile
  Network& network() { return *fNet; }

  // the pitch of the lead's lines as they are sung (or will be, where a change is not sung yet) between two song beats; a line that was
  // never sung has none. cents 0 = no pitch there: a consonant, a breath
  struct Pitch { double beat; int cents; };
  std::vector<Pitch> pitch(const std::string& track, double from, double to) const;

  static constexpr double kRest = 60;    // seconds without work until the network's memory is given back
  static constexpr double kPoll = .2;    // while a line is sung: so often it asks whether it is done
  static constexpr double kSettle = .6;  // so long after an edit it begins: a note that is still dragged is not sung
  static constexpr uint64_t kFolderMB = 600;

 protected:
  void wake(double now) override;

 private:
  struct Sound { std::shared_ptr<const std::vector<float>> wav; std::vector<float> level; Curve pitch; };  // level: each note's, so that every line is as loud as the others
  struct Want { Line line; std::string key, free; bool old = false; };  // free: the key without the changes, the same where there are none. old: its last version is heard
  struct Track { std::vector<Want> lines; std::vector<al::shelf::Line> heard; song::TempoMap tempo; bool seen = false; };  // heard: what the engine has now
  const Sound* sound(const std::string& key, const Line& line);  // from memory or the folder; null = not sung yet
  std::string fileOf(const std::string& key) const;
  bool gaveUp(const Want& w) const;
  const Want* next() const;
  const Want* leadAt(const std::string& track, double beat) const;
  bool wanted(const std::string& key) const;
  void begin(const Want& w);
  void finished(const std::string& key, bool ok, const std::string& why);
  void trim();
  void soon(double in);

  std::unique_ptr<Network> fNet;
  std::string fFolder;
  Host fHost;
  std::map<std::string, Track> fTracks;
  std::unordered_map<std::string, Sound> fSounds;
  std::unordered_map<std::string, int> fFailed;        // how often
  std::unordered_map<std::string, uint64_t> fEdited;   // lines that came through an edit: the higher, the later
  std::vector<uint64_t> fSets;                         // names given to scenes lately, the newest last
  std::string fNow;                                    // the line that is sung
  uint64_t fEdits = 0;
  double fQuietAt = 0, fIdleAt = -1, fDue = -1;
  bool fQuit = false, fAwake = false, fKeeps = false;                 // the network may hold memory; the folder has something
  std::shared_ptr<bool> fAlive = std::make_shared<bool>(true);
};

}  // namespace fn::singer
