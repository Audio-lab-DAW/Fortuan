// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: recordings survive a crash and a power cut.
//  - a recording is written into the settings folder ("takes"), not into the computer's temporary folder, which is emptied
//    at a restart. The engine brings it onto the disk every two seconds (parts/recsync.inc);
//  - the song and the tracks it belongs to stand beside it. Its files go as soon as the song itself holds the sound on the
//    disk: saved, or kept in "autosave" (core/song_keep.cpp);
//  - whatever still lies there at the next start was not kept: core/take_back.cpp puts it back into its song.
// Each open app has a folder of its own with a lock on it, which the system lets go of when the app ends in any way: a
// second open app never takes the recordings of the first one for lost ones.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fn::song { class Song; }

namespace fn::files {

// a recording that was not kept: one folder, one take per track and loop pass
struct LostTakes {
  struct Take { std::string track, name, wav; int n = 0; double beat = 0, seconds = 0, pre = 0; };
  std::string dir, name, path, kept;  // the song's name, its own file, its unsaved copy (Song::keepId)
  double bpm = 120, at = 0;           // at: when it began (seconds since 1970)
  int tries = 0;                      // how often it was put back without the song being kept after it
  std::vector<Take> takes;
  double seconds() const;
};

class TakeSafe {
 public:
  TakeSafe();
  ~TakeSafe();
  void open(const std::string& settingsDir);  // finds what was left behind; nothing is written before the first recording
  // the folder for a recording that begins now ("" settings folder: the computer's temporary one, as before)
  std::string folder(const song::Song& s);
  void ended();                               // the recording is over and its sound is in the song
  void onDisk(const song::Song& s);           // the song is saved, or kept: its recordings' files go
  std::function<void()> onEnded;              // after ended()
  std::vector<std::string> inSong(const song::Song& s) const;  // the folders whose sound is in the song, but in no file of it yet
  void forget(const std::string& dir);        // a lost one that came back another way (edit_safe.h)
  std::vector<LostTakes>& lost() { return fLost; }
  void tried(LostTakes& l);                   // noted before it is put back
  void back(const LostTakes& l, const song::Song& s);  // it is in this song now: its files go once the song is kept

 private:
  struct Lock;
  struct Mine { std::string dir; const song::Song* song; bool over; };
  std::string fRoot, fRun;
  std::unique_ptr<Lock> fLock;
  std::vector<std::unique_ptr<Lock>> fTheirs;  // folders of apps that ended, held so that only one app puts them back
  std::vector<Mine> fMine;
  std::vector<LostTakes> fLost;
  int fN = 0;
};

}  // namespace fn::files
