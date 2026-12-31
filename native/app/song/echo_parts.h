// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Echo (type ech) and the song. Its engine reads which notes echo from the scene (native/model/scene.h,
// echoLine); this finds the words in a recording, gives its picture the bars it shows, and writes the notes picked by hand.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "devices/echo_song.h"
#include "song/song.h"

namespace fn::song {

// the parts of an audio clip that sound, in beats of its content: long ones in beats of the song, so that each is a word to pick
struct SoundPart { double at = 0, len = 0; bool last = false; };  // last: at least three quarters of a beat of quiet follow
std::vector<SoundPart> soundParts(const Song& s, const Clip& c);

// before the scene is made: audio clips an Echo on "Phrase ends" hears get the ends of their phrases ("the")
// The Echo whose Throw button is held (its id) gets "hold": a held button is never in the song itself.
inline std::string gEchoHeld;
fm::Value withPhraseEnds(const Song& s, const fm::Value& song);

dev::EchoSong echoView(const Song& s, const std::string& track, double from);  // the bars from that beat on
double echoStart(const Song& s, const std::string& track, double beat);        // the two bars around that beat, or the first with notes

// what: a chip's `at` = it echoes or not, the others stay as they are now; "none" = no note echoes (Throw begins); "span|a|b"
// = the notes that sound between those beats echo as well. The Echo then stands on "Picked". One undo step.
bool echoThrow(Song& s, const std::string& track, const std::string& device, const std::string& what);

}  // namespace fn::song
