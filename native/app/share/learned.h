// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what Fortuan learns from playing, and sharing it (Ilja, 30 Dec 2026: "voluntary", "everything that it
// learns from people also should be transparent", "nothing in your face"). docs/native-ui/sharing.md.
// Only counts are kept: how early or late on the beat, how hard, how long, and how far apart notes are. No notes in order,
// no sound, no names, no number that says who. Nothing leaves the computer unless the person says so.
#pragma once
#include <array>
#include <map>
#include <string>

#include "frame/json.h"

namespace fn {
class AppCore;
}

namespace fn::share {

constexpr int kSteps = 16, kLengths = 8, kMoves = 25;  // sixteenths of a bar; note lengths; -12 .. +12 semitones
constexpr int kEnough = 50;    // fewer notes than this say nothing: never sent
constexpr int kAsk = 500;      // this many new notes are worth asking about
constexpr size_t kSmall = 64 * 1024;  // bytes: what goes by itself; anything bigger asks first
constexpr int kSend = 200;     // and this many are sent by itself, once Automatically is chosen

// What was learned since the last sharing. Plain sums, so that the sums of many people can be added up.
struct Learned {
  int notes = 0;
  std::array<int, kSteps> step{}, late{}, loud{};  // on the grid while the song ran: how many, milliseconds behind (< 0 ahead), velocity 0..127
  std::array<int, kLengths> len{};                 // under 60, 120, 250, 500 ms, 1, 2, 4 s, longer
  std::array<int, kMoves> move{};                  // from one note to the next

  frame::Json json() const;
  static Learned read(const frame::Json& j);  // what does not fit is left out
};

// Takes the played notes and adds them up. UI thread; a few additions a note.
struct Listener {
  Learned learned;
  // beat: where the song stood when it was heard (NaN = stopped); t: seconds
  void note(const std::string& track, int pitch, float vel, bool on, double beat, double bpm, double t);
  void forget() { *this = {}; }
 private:
  std::map<std::pair<std::string, int>, double> fDown;
  std::map<std::string, std::pair<int, double>> fLast;  // per track: the note before and when
};

std::string inWords(const Learned& l);                    // what it says, for a person
std::string asSent(const Learned& l);                     // every number that goes, readable
std::string bodyOf(const Learned& l);                     // what is sent: the numbers, the version, the kind of computer

void install(AppCore& app);
void frame(AppCore& app);        // after a drawn picture: asks or sends when there is enough and nothing plays
void open(AppCore& app);         // the window "What Fortuan learned"
Listener& listener(AppCore& app);
bool send(AppCore& app);         // now; false = not enough, or this copy cannot go online

}  // namespace fn::share
