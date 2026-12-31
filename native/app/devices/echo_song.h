// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the picture of the Echo (type ech) knows of the song: two bars of its track with the notes, the chords
// and how loud it is. The dock hands it over whenever the song or the bars change (song/echo_parts.h makes it); the picture
// only draws it. By the device's id, kept while the app runs.
#pragma once
#include <string>
#include <vector>

#include "value.h"

namespace fn::dev {

struct EchoSong {
  static constexpr double kLen = 8, kBack = 16;  // beats that show; beats before them whose echoes still reach in
  static constexpr int kBins = 24;               // of `wave` in a beat
  struct Chip {
    double b = 0, e = 0;                // where it sounds, beats of the song
    int pc = 0;                         // a note: its pitch class, 0 to 11
    bool own = false, last = false;     // picked by hand; the end of a phrase
    bool off = false;                   // the next chord does not hold it
    bool sound = false;                 // a part of a recording
    std::string at;                     // what echoThrow takes: "clip|note", a recording's part "clip|from|length"
  };
  struct Chord { double b = 0; int notes = 0; std::string name; };
  double from = 0;                      // the first beat that shows
  std::vector<Chip> chips;              // from kBack before it
  std::vector<Chord> chords;            // the same
  std::vector<float> wave;              // how loud the track is, 0 to 1, from kBack before the first beat
};

const EchoSong* echoSong(const std::string& deviceId);  // null: nothing is known of a song (a thumbnail, a test)
void setEchoSong(const std::string& deviceId, EchoSong v);

// the time as a note: the lengths it stays on when it is moved (beats), their names ("1/8 dotted"), any other in ms
double echoSnap(double beats);
std::string echoTime(double beats, double bpm);
int echoCount(double rep);  // how many echoes are heard at Repeats 0..100 %: 1 to 8, 8 = or more

}  // namespace fn::dev
