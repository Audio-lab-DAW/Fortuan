// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: what each pad stands for in the song. The player plays along; every pad's hits are compared with everything that
// sounds, both ways (does the sound come when the pad is hit, is the pad hit when the sound comes), the player's own lateness taken out.
// The result is a table made ahead (Table), so a hit is only a look-up: nothing is worked out between the finger and the sound.
//   The same pads at the same places give the song back: every slice of what the pads took over sounds once, in its place.
//   What no pad took over plays on by itself. Other pads, or other moments, are variations.
// Times are beats from the start of the section; the section goes round, so hits of several rounds count on (at >= len).
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include "perform/shapes.h"

namespace fn::perform {

struct Slice { int id = 0, stem = 0, kind = 0, note = -1; double at = 0, len = 0; float gain = 1; };
struct Hit { int pad = 0; double at = 0; float vel = 1; };
struct Vary { int id = 0, of = 0; float amount = 0; };  // a variation of a slice, made ahead
struct Section { double len = 16, bpm = 120; std::vector<Slice> slices; };

struct Link {
  int pad = 0;
  int stem = -1, kind = -1, note = -1;  // -1: more than one, or none (stem)
  float sure = 0;                       // 0..1
  std::vector<int> slices;              // that it plays when the same is played again
  std::vector<int> heads;               // those of them that were hit; the others follow the one before by themselves. Empty: all
};

struct Learned {
  std::vector<Link> links;
  std::vector<Shape> shapes;  // split where touching pads turned out to be different instruments
  double late = 0;            // seconds the player is behind the song (below 0: ahead)
  const Link* of(int pad) const { for (auto& l : links) if (l.pad == pad) return &l; return nullptr; }
};
Learned learn(const Section& s, const std::vector<Hit>& hits, int cols, int rows);
// Played along once more: it adds. A pad that is not touched keeps what it has; one that is played again changes only when the new
// one is sure.
Learned learnMore(const Section& s, const Learned& before, const std::vector<Hit>& hits, int cols, int rows);
std::vector<Shape> shapesOf(const Section& s, const std::vector<Link>& links, int cols, int rows);
// The pad that brings the song back as it was (Stage::home): a corner that nobody uses, top right first. -1: nothing is linked, or no pad is left
int homePad(const Learned& l, int cols, int rows);

// The pads that nobody played vary the song: each like the nearest linked pad, the further away the further from the song.
struct Free { int pad = 0, lead = 0, ring = 1; float amount = 0; };  // ring: pads from the nearest linked one; 1 also inside a shape
std::vector<Free> freePads(const Learned& l, int cols, int rows);  // without the home pad

// What a hit does. Fixed size, no memory taken while playing.
struct Play { int slice = -1, vary = -1; double after = 0; };  // after: beats from the hit until it sounds
struct Plays {
  static constexpr int MAX = 32;
  enum Kind : uint8_t { Nothing, Song, Variation, Home } kind = Nothing;
  int n = 0;
  double room = 0;   // Song: beats to half way to the nearest other moment of the pad; the nearer to it, the less the place says
  float sure = 0;    // Song: of the pad's link
  int base = -1;     // Variation: the slice of its lead at this place, what a held pad is remembered by
  double place = 0;  // Song: the beat in the song that was meant, for the clock that follows the player (follow_you.h)
  std::array<Play, MAX> play;
};

// What adapting changed (adapt.h): written on the app's thread, read by the sound thread while it plays. The ids never change.
struct Bias {
  static constexpr int PADS = 128;
  Bias(const std::vector<Slice>& s, const std::vector<Vary>& v) {
    for (auto& x : s) slices.push_back(x.id);
    for (auto& x : v) varies.push_back(x.id);
    std::sort(slices.begin(), slices.end()); std::sort(varies.begin(), varies.end());
    like = std::vector<std::atomic<float>>(varies.size());
    pin = std::vector<std::atomic<int>>(slices.size() * PADS);
    for (auto& x : pin) x = -1;
    for (auto& x : held) x = -1;
  }
  static int at(const std::vector<int>& a, int id) { const auto i = std::lower_bound(a.begin(), a.end(), id); return i == a.end() || *i != id ? -1 : (int)(i - a.begin()); }
  int varyAt(int id) const { return at(varies, id); }
  std::atomic<int>* pinOf(int pad, int slice) { const int i = at(slices, slice); return i < 0 || pad < 0 || pad >= PADS ? nullptr : &pin[(size_t)i * PADS + (size_t)pad]; }
  int pinned(int pad, int slice) const { const int i = at(slices, slice); return i < 0 || pad < 0 || pad >= PADS ? -1 : pin[(size_t)i * PADS + (size_t)pad].load(std::memory_order_relaxed); }
  std::vector<int> slices, varies;          // ids, rising
  std::array<std::atomic<float>, PADS> late{};  // seconds, of a pad against the others
  std::vector<std::atomic<float>> like;     // 0..1, of each variation
  // a pad that is held plays the same in every round
  std::array<std::atomic<int>, PADS> held{};    // the round it stays in, or -1
  std::vector<std::atomic<int>> pin;        // base slice, pad: what it played there. A variation, or -2 - slice for the song's own sound; -1: nothing yet
};

class Table {
 public:
  static constexpr int PADS = 128;
  Table() = default;
  Table(const Section& s, const Learned& l, const std::vector<Vary>& v, int cols, int rows);
  // you: 0..1, how much the player is pulled to the song: an early hit waits for its place, a late one sounds at once
  // reach: which variations free pads take: 0 the nearest to the song, .5 all of them in turn, 1 the farthest
  // Free pads that are open at the same moment all play something different, and each takes the next one in the next round
  // open: free pads up to this ring sound
  Plays hit(int pad, double beat, float you = 0, float reach = .5f, int open = PADS, const Bias* bias = nullptr);
  const std::vector<int>& backing() const { return fBacking; }  // slices that no pad took over: they play on by themselves
  int home() const { return fHome; }
  int leads(int pad) const { return pad >= 0 && pad < PADS ? fPad[(size_t)pad].lead : -1; }  // a variation pad: the linked pad it comes from
  void restart() { for (auto& e : fEvents) e.round = -1; }

 private:
  struct Event { double at = 0, early = 0, late = 0; int first = 0, n = 0; long long round = -1; };  // a taken moment and what follows it (fRun)
  struct Run { int slice = 0; double after = 0; };
  struct Voice { double at = 0; int slice = 0; int vary0 = 0, varies = 0; };
  struct Pad { int first = 0, n = 0; int voice0 = 0, voices = 0; int lead = -1, ring = 0, rank = 0, leads0 = 0, leads = 0; float amount = 0, sure = 1; };
  int voiceAt(const Pad& lead, double x) const;  // its sound at this place: the one that began last
  Play variation(int pad, double x, long long round, float reach, int open, const Bias* bias, int& base) const;
  std::array<Pad, PADS> fPad{};
  std::vector<Event> fEvents;
  std::vector<Run> fRun;
  std::vector<Voice> fVoice;
  std::vector<Vary> fVary;  // by slice, then amount
  std::vector<int> fBacking;
  std::vector<int> fFree;   // free pads, the nearest first
  std::vector<int> fLeads;  // of each free pad all linked ones, the nearest first
  std::vector<std::pair<int, int>> fOf;  // variation -> slice, rising
  int fHome = -1;
  double fLen = 16;
};

}  // namespace fn::perform
