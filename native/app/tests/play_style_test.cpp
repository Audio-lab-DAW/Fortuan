// Fortuan Native (task PS1): play styles (files/play_style.h), headless. Only files/play_style.cpp is needed:
//   clang++ -std=c++17 -I native/app native/app/tests/play_style_test.cpp native/app/files/play_style.cpp -o ps && ./ps
// Exit code 0 = every check passed.
#include <cstdio>
#include <vector>

#include "files/play_style.h"

using namespace fn::files::style;

namespace {
int failed = 0;
void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++failed;
}
// a line of notes: n notes, one every `gap` beats, each `len` long, the keys cycling through `keys`
std::vector<Hit> line(double at, int n, double gap, double len, std::vector<int> keys) {
  std::vector<Hit> o;
  for (int i = 0; i < n; ++i) o.push_back({at + i * gap, at + i * gap + len, keys[(size_t)i % keys.size()], 0.8});
  return o;
}
int count(const std::vector<Style>& st, Style s) {
  int c = 0;
  for (Style x : st) c += x == s;
  return c;
}
bool all(const std::vector<Style>& st, Style s) { return count(st, s) == (int)st.size(); }
}  // namespace

int main() {
  const Profile def;

  // fast runs: sixteenths, one key after another
  {
    auto h = line(0, 16, 0.25, 0.2, {60, 62, 64, 65, 67, 69, 71, 72});
    check(all(classify(h, def), Style::Run), "16ths with changing keys are Run");
  }
  // a trill and a roll: the same key again and again, fast
  {
    auto h = line(0, 12, 0.125, 0.1, {60});
    check(count(classify(h, def), Style::Repeat) >= 11, "32nds on one key are Repeat (the first has no earlier key)");
    std::vector<Hit> t;
    for (int i = 0; i < 12; ++i) t.push_back({i * 0.25, i * 0.25 + 0.2, i % 2 ? 61 : 60, 0.8});
    check(count(classify(t, def), Style::Repeat) >= 10, "a trill between two keys is Repeat (the first two have no earlier key)");
  }
  // pads: held two to four beats, the next notes land under them
  {
    std::vector<Hit> h;
    for (int i = 0; i < 4; ++i) for (int k : {48, 55, 60}) h.push_back({i * 1.0, i * 1.0 + 3.0, k, 0.6});
    check(all(classify(h, def), Style::Pad), "held 3-beat notes under each other are Pad");
  }
  // chords: several keys struck together, not held
  {
    std::vector<Hit> h;
    for (int i = 0; i < 4; ++i) for (int k : {60, 64, 67}) h.push_back({i * 1.0, i * 1.0 + 0.5, k, 0.8});
    check(all(classify(h, def), Style::Chord), "3 keys struck together, 0.5 beat, are Chord");
  }
  // a slow single line: quarter notes, legato
  {
    auto h = line(0, 8, 1.0, 0.9, {60, 62, 64, 65, 67, 65, 64, 62});
    check(all(classify(h, def), Style::Line), "slow legato quarters are Line");
  }
  // stabs: short separate notes, not fast
  {
    auto h = line(0, 8, 1.0, 0.2, {60, 62, 64, 65, 67, 65, 64, 62});
    check(all(classify(h, def), Style::Stab), "short separate quarters are Stab");
  }
  // a mixed take: a fast run, then a pad, then a slow line, all in one recording
  {
    std::vector<Hit> h = line(0, 8, 0.25, 0.2, {60, 62, 64, 65, 67, 69, 71, 72});
    std::vector<Hit> pad = {{2.0, 6.0, 48, 0.6}};
    auto slow = line(8.0, 4, 1.0, 0.9, {60, 62, 64, 65});
    h.insert(h.end(), pad.begin(), pad.end());
    h.insert(h.end(), slow.begin(), slow.end());
    auto st = classify(h, def);
    check(st[0] == Style::Run && st[7] == Style::Run, "a fast run inside a mixed take is Run");
    check(st[8] == Style::Pad, "a held note inside a mixed take is Pad");
    check(st[9] == Style::Line && st[12] == Style::Line, "a slow line inside a mixed take is Line");
  }
  // the order given is the order handed back (notes not sorted)
  {
    std::vector<Hit> h = {{1.0, 1.9, 62, 0.8}, {0.0, 0.2, 60, 0.8}, {0.25, 0.45, 61, 0.8}};
    auto st = classify(h, def);
    check(st[0] == Style::Line || st[0] == Style::Run, "unsorted input: each note keeps its own slot");
    check(st[1] == Style::Run && st[2] == Style::Run, "unsorted input: the fast pair is Run in the right slots");
  }
  // learning: a fast player's 16ths and a slow player's 8ths both count as runs in their own take
  {
    std::vector<Hit> fastTake = line(0, 32, 0.25, 0.2, {60, 62, 64, 65, 67, 69, 71, 72});
    std::vector<Hit> slowTake = line(0, 16, 0.5, 0.45, {60, 62, 64, 65, 67, 69, 71, 72});
    Profile pf = read(fastTake), ps = read(slowTake);
    check(pf.fast <= 0.26, "the limit of a fast take is about a 16th");
    check(ps.fast >= 0.49, "the limit of a slow take is about an 8th");
    check(all(classify(slowTake, ps), Style::Run), "8ths are Run for a player who plays 8ths");
  }
  // a learner keeps a player's limits across takes and moves a part of the way each time
  {
    Learner L;
    L.add(line(0, 32, 0.25, 0.2, {60, 62, 64, 65}));
    const double first = L.profile().fast;
    L.add(line(0, 32, 0.5, 0.45, {60, 62, 64, 65}));
    const double second = L.profile().fast;
    check(first < second && second < 0.5, "the learner moves its limit toward the new take, not all the way");
    Learner few;
    few.add(line(0, 3, 0.25, 0.2, {60}));
    check(few.profile().heard == 0, "fewer than 8 notes teach nothing");
  }
  std::printf("%s\n", failed ? "FAILED" : "all checks passed");
  return failed ? 1 : 0;
}
