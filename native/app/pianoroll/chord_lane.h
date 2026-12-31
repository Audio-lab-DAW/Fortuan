// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NTE): editing the song's chord lane, as in the old app (its CLN and FTC blocks). Pure: no window, no song.
// A chord is a LaneChord {b start beat, l beats, r root 0..11, q quality}; bars are 4 beats, as everywhere in the native app.
#pragma once
#include "include/core/SkColor.h"
#include <string>
#include <utility>
#include <vector>

#include "pianoroll/note_ops.h"

namespace fn::pr {

using Lane = std::vector<LaneChord>;

// sorted, no overlaps (a chord ends where the next one starts), nothing without length
Lane laneNorm(Lane l);
// chord c goes in and wins: what it covers is cut, a longer chord under it is split around it
Lane lanePlace(const Lane& l, const LaneChord& c);
int laneFind(const Lane& l, double b);   // the chord that starts at b, -1 none
int laneAt(const Lane& l, double b);     // the chord that sounds at b, -1 none

// the chord of degree 1..7 of the key (its own thirds; sevenths when asked). A scale without seven notes counts as major or minor.
struct Key7 { int root = 0; bool minor = false; std::vector<int> steps; };
Key7 key7(int root, int scale);          // scale = index in scales()
LaneChord degree(const Key7& k, int deg, bool sevenths = false);
std::string roman(const Key7& k, const LaneChord& c);  // "vi", "bVII", "vii°"
SkColor chordColor(int root);                          // a colour for each chord (Ilja's pick, 31 Dec 2026), neighbours in fifths apart
int chordJob(const Key7& k, const LaneChord& c);        // 0 home, 1 away, 2 tension, 3 outside the key: the lane's colours

struct Progression { const char* name; int deg[4]; bool minor = false; };
// its four chords in the song's key: a major progression in a minor key stands in that key's relative major (A minor: C G Am F)
std::vector<LaneChord> progressionChords(const Key7& k, const Progression& p, bool sevenths = false);
std::string progressionName(const Key7& k, const Progression& p, bool sevenths = false);  // "Pop: C G Am F"
const std::vector<Progression>& progressions();        // the page's FTC.PRE
Lane fillBars(const Lane& pattern, double from, double to);  // one chord per bar, the pattern repeats
Lane replaceRange(const Lane& l, double from, double to, const Lane& with);

bool splitChord(Lane& l, int i);         // in half; false when it is too short
int repeatChord(Lane& l, int i);         // the same chord again right after it; returns its index
int addChordAt(Lane& l, double b, const Key7& k);  // fills the bar (up to the next chord) with the chord before it, or the key's first

// a chord as notes from beat 0: 0 block, 1 strum, 2 arpeggio, 3 the root as bass (the page's ftcNotes)
std::vector<Note> chordNotes(const LaneChord& c, int voicing, int octave);
// the whole lane between two song beats as notes, from beat 0 = `from`
std::vector<Note> laneNotes(const Lane& l, int voicing, int octave, double from, double to);

}  // namespace fn::pr
