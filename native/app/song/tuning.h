// Fortuan Native: the song's own tuning (30 Dec 2026, the Roast Room: "own tunings: load a scale file, or drag a key up or down").
// What a song keeps and how the engine hears it: model/song_tuning.h. Here it is as the app changes it, and as a Scala file (.scl).
#pragma once
#include <algorithm>
#include <string>
#include <vector>

#include "value.h"

namespace fn::song {

struct Tuning {
  std::string name;
  int root = 0;                 // 0..11, the key the scale starts on
  double a4 = 440;              // concert pitch
  double c0 = 0;                // cents the first note was moved
  std::vector<double> c;        // cents of the steps above it, the last one is where the scale starts again

  static Tuning equal(int steps = 12, double round = 1200);
  static Tuning of(const fm::Value& tun);   // a song's "tun"; none: twelve equal steps
  fm::Value value() const;                  // null when it is the usual tuning: the song then keeps nothing

  int steps() const { return (int)c.size(); }
  double round() const { return c.empty() ? 1200 : c.back(); }
  double at(int step) const { return step == 0 ? c0 : c[(size_t)step - 1]; }      // 0 .. steps()-1
  double even(int step) const { return round() * step / std::max(1, steps()); }   // where equal steps would put it
  double off(int step) const { return at(step) - even(step); }
  void put(int step, double cents) { (step == 0 ? c0 : c[(size_t)step - 1]) = cents; }
  bool usual() const;

  // a Scala file; false: err says why, and nothing was changed. The key it starts on and the concert pitch stay
  bool readScala(const std::string& text, const std::string& fileName, std::string& err);
  std::string scala() const;
};

struct ReadyTuning { const char* name; const char* what; Tuning (*make)(); };
const std::vector<ReadyTuning>& readyTunings();

}  // namespace fn::song
