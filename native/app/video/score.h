// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what a song knows of its film (docs/native-ui/video.md). S.video = {path, name, at, dur, fps, w, h, tc, snd,
// moments [{id, kind, name, s, len, must}], cuts [seconds], sounds [{id, kind, name, a, b, done}], mood [[second, 0..1]],
// lufs, room}. Every time in it is a second of the film; `at` = the song's second at which the film begins. Nothing in it follows
// the tempo or an edit of the song's time: the film stays, the music moves. A track with `film` true stays with it
// (song/tempo_follow.cpp: its clips keep their seconds when the tempo changes).
#pragma once
#include <string>
#include <vector>

#include "include/core/SkColor.h"
#include "value.h"

namespace fn::song { class Song; }
namespace fn::ui { struct Theme; }

namespace fn::video {

enum class Kind { Cut, Action, Title, Speech, Feeling, Silence };
constexpr int kKinds = 6;
enum class Sound { Effect, Foley, Ambience, Speech, Music };
constexpr int kSounds = 5;
const char* kindId(Kind k);          // "action", as the song keeps it
const char* kindName(Kind k);        // "Action"
const char* soundId(Sound s);
const char* soundName(Sound s);
SkColor kindCol(const ui::Theme& t, Kind k);
SkColor soundCol(const ui::Theme& t, Sound s);

struct Moment {
  std::string id, name;
  Kind kind = Kind::Action;
  double s = 0, len = 0;             // len: Silence, how long the music holds
  bool must = false;
};
struct Need {                        // a sound the film asks for
  std::string id, name;
  Sound kind = Sound::Effect;
  double a = 0, b = 1;
  bool done = false;
};
struct Mood { double s = 0, v = 0.5; };

struct Score {
  bool on = false;                   // there is a film
  std::string path, name;
  double at = 0, dur = 0, fps = 25, tc = -1;
  int w = 0, h = 0;
  bool sound = false;                // the file has sound
  double lufs = -14;                 // the loudness to aim at, 0 = none
  bool room = true;                  // the music goes down a little under speech (Song::speechRoom)
  std::vector<double> cuts;          // the first frame of every shot but the first
  std::vector<Moment> moments;       // by time
  std::vector<Need> needs;           // by start
  std::vector<Mood> mood;            // by time

  static Score of(const fm::Value& video);
  fm::Value value() const;
  void sort();
  int moment(const std::string& id) const;  // -1 = none
  int need(const std::string& id) const;
  int musts() const;
  int open() const;                  // sounds still to be made
  double frame(double s) const;      // s on the start of a frame
  double shotStart(double s) const;  // of the shot at s
  double shotEnd(double s) const;
  double moodAt(double s) const;     // -1 = no line drawn
  std::string clock(double s) const; // the film's own time code, "01:00:12:08", or "0:12:08"
};

std::string newId();
// written as one undo step; false = nothing was changed
bool keep(song::Song& S, const Score& sc, const char* label);

// what stands in the way of a new cut of the film (reconform): the shots of the old one found again in the new one
struct Shot { double a = 0, b = 0; std::vector<uint8_t> look; };  // look: a small picture of its first and its middle frame
struct Match { int from = -1, to = -1; double skip = 0; };  // the old shot, the new one (-1 = gone, new); skip: seconds the new one begins later in it
std::vector<Match> matchShots(const std::vector<Shot>& was, const std::vector<Shot>& now);
// a second of the old film in the new one; -1 = it is gone
double moved(double s, const std::vector<Shot>& was, const std::vector<Shot>& now, const std::vector<Match>& m);

}  // namespace fn::video
