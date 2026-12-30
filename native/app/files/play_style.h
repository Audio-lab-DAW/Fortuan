// Fortuan Native: how a note was played, found from the notes themselves (play styles, task PS1).
// A recording of played notes is split by style, so a fast run and a held pad can sit on two tracks and play together:
//  - Run: fast, one note after another (16ths, a scale, a fast melody);
//  - Repeat: the same key again and again, fast (a trill, a roll, an ostinato);
//  - Chord: several keys struck together, not held long;
//  - Pad: held long, the note rings on under the next ones;
//  - Stab: short and separate, not fast (staccato chords and hits);
//  - Line: slow, single notes that are neither short nor held (a slow melody, a legato line).
// The speed counts from the player: the "fast" limit and the "long" limit are read from the notes played (a percentile of the
// gaps and the lengths), kept between takes (Learner), and kept inside fixed bounds, so a slow player's 8ths are still runs.
// No window, no engine, no clock: beats in, styles out. Used by files/note_rec (the split on record).
#pragma once
#include <cstdint>
#include <vector>

namespace fn::files::style {

enum class Style : uint8_t { Run, Repeat, Chord, Pad, Stab, Line };
constexpr int kStyles = 6;
const char* name(Style s);

// One played note, in beats on the song's line.
struct Hit {
  double s = 0, e = 0;  // start and end
  int p = 60;           // key
  double v = 0.8;       // velocity 0..1
};

// The two limits of a player, in beats.
struct Profile {
  double fast = 0.25;  // a gap between two notes at most this long is fast
  double longNote = 2; // a note held at least this long is a pad
  int heard = 0;       // notes the limits were read from (0 = the defaults)
};

// Limits read from a take: the gap that 35% of the gaps stay under, and the length that 80% of the notes stay under,
// each kept between fixed bounds. Fewer than 8 notes: the defaults.
Profile read(const std::vector<Hit>& hits);

// Keeps a player's limits across takes: the new reading moves the old one part of the way (weight 0..1 for the new one).
class Learner {
 public:
  const Profile& profile() const { return fP; }
  void add(const std::vector<Hit>& hits, double weight = 0.35);
 private:
  Profile fP;
};

// The style of each hit, in the order given (the hits are sorted by start inside).
std::vector<Style> classify(const std::vector<Hit>& hits, const Profile& p);

}  // namespace fn::files::style
