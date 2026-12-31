// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Push live performer: the song in slices, played by the pads and by itself. One Stage makes the sound from the hits:
//   what no pad took over plays on (backing); a linked pad plays its slices; a free pad plays a variation.
//   Every stem is one line of sound: what starts in it ends what was sounding in it. So no voice can hang.
//   The clock follows the player (follow_you.h). Every slice starts on its beat: when the song goes faster the one before is cut,
//   when it goes slower the held part of a slice goes round, and long sounds are spliced where the wave looks the same. Nothing is
//   resampled, so the pitch stays, and at the song's own speed nothing is touched: every sample is the original's.
// Two slices side by side in the song that meet within 0.4 ms are one sound, without any fade.
// render() and hit() take no memory and never wait: they belong to the sound thread. The Set is made ahead on another thread.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "perform/follow_you.h"
#include "perform/links.h"

namespace fn::perform {

struct Sound {
  std::vector<float> l, r;       // r empty: mono
  int hold0 = 0, hold1 = 0;      // the part that may go round, from the sound's first sample; the same: none
  bool alike = true;             // its two ends resemble each other
};

struct Stems {  // the loop's audio, all at one rate; together the stems are the song
  double rate = 48000;
  long long frames = 0;          // of the loop
  long long pre = 0;             // samples in each stem before the loop's first beat (at least `lead`, unless seamless)
  int lead = 0;                  // a slice's sound begins this much before its beat; variations begin and end there too
  bool seamless = false;         // the loop's end runs into its own beginning
  std::vector<Sound> stem;       // by Slice::stem
  std::vector<std::pair<int, Sound>> varied;           // by Vary::id, rising
  struct Hold { int slice = 0, a = 0, b = 0; bool alike = true; };
  std::vector<Hold> holds;       // of the slices themselves, rising
};

struct Set {  // everything the sound thread needs
  struct Seg { int slice = -1, stem = 0, kind = 0; long long from = 0, to = 0, hold0 = 0, hold1 = 0; bool alike = true, taken = false, large = false; int pad = -1; };
  std::shared_ptr<const Stems> stems;
  Section song;
  Table table;
  double late = 0, fpb = 24000;
  std::vector<Seg> segs;                  // by stem, then place; side by side, they fill their stem
  std::vector<std::pair<int, int>> byId;  // slice id -> seg, rising
  std::array<float, Table::PADS> calm{};  // beats without a hit after which the song plays the pad's part again
  std::vector<int> first;                 // of each stem in segs, and one behind the last
  // null when the stems do not fit the song
  static std::unique_ptr<Set> make(std::shared_ptr<const Stems> a, Section s, const Learned& l, const std::vector<Vary>& v, int cols, int rows);
};

class Stage {
 public:
  static constexpr int STEMS = 16;
  void start(Set* s);                  // from the loop's first beat; the caller keeps the Set alive
  void swap(Set* s);                   // the same song and stems, newly learned: nothing stops
  void fader(float f) { const auto x = FollowYou::joined(f); fader(x.song, x.you); }
  void fader(float song, float you) { fClock.fader(song); fYou = you; }
  void push(double bpm) { fClock.speed(bpm); }  // another speed by hand
  void band(bool on) { fBand = on; }     // off: only what the pads play is heard
  void reach(float x) { fReach = x; }    // how far the free pads go from the song: 0 near, .5 as the pad lies, 1 far
  void open(int ring) { fOpen = ring; }  // free pads up to this ring sound (Free::ring)
  void bias(const Bias* b, bool variants) { fBias = b; fBiasVary = variants; }  // what adapting changed (adapt.h); the caller keeps it alive
  void rescue(bool on) { fRescue = on; }  // a part whose pad is left alone for a while is played by the song again, until the next hit
  void strict(bool on) { fStrict = on; }  // a linked pad away from its moments: nothing
  struct Said { Plays::Kind kind = Plays::Nothing; double beat = 0; int slice = -1, vary = -1; };
  Said hit(int pad, int at = 0, double ago = 0);  // at: frames into the next render(); ago: seconds since the finger came down
  void render(float* l, float* r, int frames) { render(l, r, frames, -1, l, r); }  // adds to l and r
  void render(float* l, float* r, int frames, int apart, float* al, float* ar);     // that stem to al and ar instead
  double beat() const { return fClock.beat(); }
  double bpm() const { return fClock.bpm(); }
  double ahead() const { return fClock.ahead(); }
  int voices() const { int n = 0; for (auto& x : fLane) for (auto& v : x.v) n += v.on; return n; }
  long long splices() const { return fSplices; }
  long long holds() const { return fHolds; }
  long long lost() const { return fLost; }  // hits that found no room (never seen)

 private:
  static constexpr int CHUNK = 32;
  struct Voice {
    bool on = false, own = false;       // own: the stem's player began it
    int seg = -1;
    const Sound* var = nullptr;
    long long var0 = 0;                 // where the variation lies in the loop
    long long pos = 0, to = 0;          // in the loop
    long long hold0 = 0, hold1 = 0;
    bool alike = true;
    double ref = 0, slip = 0;           // the song frame its beginning belongs to; how far from it the pad was
    long long old = 0; int cross = 0, crossLen = 1; bool equal = false;  // a jump: the place it leaves, frames left
    int in = 0, inLen = 1;
    int out = 0, outLen = 0;            // outLen > 0: something else took the stem
    int ring = -1;                      // behind its end
  };
  struct Due { bool on = false; long long frame = -1; double at = 0, ref = 0; int seg = 0; const Sound* var = nullptr; };  // frame, or song frame `at`
  struct Lane {
    std::array<Voice, 6> v;
    int now = -1;
    std::array<Due, 24> due;
    int next = 0; long long round = 0;  // the stem's own player: the seg it comes to
  };
  void lane(Lane& x, int stem, float* l, float* r, int n);
  void begin(Lane& x, int seg, const Sound* var, bool onBeat, double ref, double now);
  void mix(Lane& x, int stem, float* l, float* r, int a, int b);
  void keepUp(Lane& x, int stem, double now, int n);
  void look(const Voice& v, int stem, long long p, float& l, float& r) const;
  bool goesOn(const Voice& v, const Set::Seg& g, long long p, int ahead) const;
  double turn() const { return fSet->song.len * fSet->fpb; }

  Set* fSet = nullptr;
  FollowYou fClock;
  float fYou = 0, fReach = .5f;
  int fOpen = Table::PADS;
  const Bias* fBias = nullptr;
  bool fBiasVary = true;
  bool fBand = true, fRescue = false, fStrict = false;
  std::array<double, Table::PADS> fLast{};  // the beat of each pad's last hit
  double fSpeed = 1;
  long long fFrame = 0;                 // rendered since start
  std::array<Lane, STEMS> fLane;
  long long fSplices = 0, fHolds = 0, fLost = 0;
};

}  // namespace fn::perform
