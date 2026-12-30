// Push live performer: shapes on the pads, what each pad stands for, the exact replay, and the song that follows the player.
//   fortuan_native_perform_test [--songs N]      (exit 0 = every check passed)
// Songs and players here are made up; real playing is judged by ear.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <set>

#include "perform/follow_you.h"
#include "perform/links.h"
#include "perform/shapes.h"

using namespace fn::perform;

static int gBad = 0, gAll = 0;
static void ok(bool b, const std::string& what) { ++gAll; if (!b) ++gBad; std::printf("%s %s\n", b ? "ok  " : "FAIL", what.c_str()); }
static std::string num(double v, int d = 1) { char b[32]; std::snprintf(b, sizeof b, "%.*f", d, v); return b; }

// a picture of the pads, top row first
static std::vector<int> pads(std::vector<std::string> rows) {
  std::vector<int> p;
  const int h = (int)rows.size();
  for (int r = 0; r < h; ++r) for (int x = 0; x < (int)rows[(size_t)r].size(); ++x) if (rows[(size_t)r][(size_t)x] == '#') p.push_back((h - 1 - r) * 8 + x);
  return p;
}
static std::vector<Shape> sh(std::vector<std::string> rows) { return shapesOf(pads(std::move(rows)), 8, 8); }

static void shapes() {
  struct One { const char* what; std::vector<std::string> rows; Shape::Kind kind; const char* name; size_t holes; };
  const One all[] = {
      {"one pad", {"#"}, Shape::Dot, "One pad", 0},
      {"square", {"##", "##"}, Shape::Block, "Square 2 x 2", 0},
      {"long square", {"###", "###"}, Shape::Block, "Block 3 x 2", 0},
      {"row", {"####"}, Shape::Row, "Row of 4", 0},
      {"column", {"#", "#", "#"}, Shape::Column, "Column of 3", 0},
      {"diagonal", {"..#", ".#.", "#.."}, Shape::Diagonal, "Diagonal of 3", 6},
      {"ring", {"###", "#.#", "###"}, Shape::Ring, "Ring 3 x 3", 1},
      {"on, off, on", {"#.#.#"}, Shape::Stripes, "Stripes 5 x 1", 2},
      {"on, off, on, upwards", {"#", ".", "#", ".", "#", ".", "#"}, Shape::Stripes, "Stripes 1 x 7", 3},
      {"lines with gaps", {"#.#.#", "#.#.#"}, Shape::Stripes, "Stripes 5 x 2", 4},
      {"top, bottom, top", {"#.#.", ".#.#"}, Shape::Zigzag, "Zigzag of 4", 2},
      {"checkers", {"#.#", ".#.", "#.#"}, Shape::Checker, "Checkers 3 x 3", 4},
      {"corner", {"#..", "#..", "###"}, Shape::Corner, "Corner 3 x 3", 0},
      {"cross", {".#.", "###", ".#."}, Shape::Cross, "Cross 3 x 3", 0},
      {"any other", {"##.", ".##", "..#"}, Shape::Free, "Shape of 5", 0},
  };
  for (auto& o : all) {
    const auto s = sh(o.rows);
    const bool diag = o.kind == Shape::Diagonal;  // a line has nothing inside
    ok(s.size() == 1 && s[0].kind == o.kind && s[0].name() == o.name, std::string("shape: ") + o.what + (s.empty() ? "" : " = " + s[0].name()) + ", " + std::to_string(s.size()) + " found");
    if (!s.empty() && o.kind != Shape::Corner && o.kind != Shape::Free && !diag) ok(s[0].holes.size() == o.holes, std::string("free pads inside: ") + o.what + " " + std::to_string(s[0].holes.size()));
  }
  // Ilja's example: six in a block, four on the right
  auto s = sh({"......#.", "......#.", "###...#.", "###...#."});
  ok(s.size() == 2 && s[0].name() == "Block 3 x 2" && s[1].name() == "Column of 4", "six in a block and four beside it are two shapes");
  s = sh({"......#.", "........", "......#.", "........", "###...#.", "........", "###...#."});
  ok(s.size() == 3 && s.back().kind != Shape::Dot, "six pads and four with a pad between each");
  s = sh({"####.#", "####.#"});
  ok(s.size() == 2, "a block and a column one pad apart stay two shapes");
  // every shape is found wherever it stands, and no pad is lost or counted twice
  std::mt19937 r(1);
  int bad = 0;
  for (int k = 0; k < 20000; ++k) {
    std::vector<int> p;
    const double d = std::uniform_real_distribution<>(0, .8)(r);
    for (int i = 0; i < 64; ++i) if (std::uniform_real_distribution<>()(r) < d) p.push_back(i);
    std::vector<int> got;
    for (auto& x : shapesOf(p, 8, 8)) {
      got.insert(got.end(), x.pads.begin(), x.pads.end());
      for (int h : x.holes) bad += std::count(p.begin(), p.end(), h) > 0;
    }
    std::sort(got.begin(), got.end());
    bad += got != p;
  }
  ok(!bad, "20000 random pictures: every pad is in exactly one shape");
  // it keeps its number while it is drawn
  std::vector<Shape> was, now;
  int next = 1, first = 0;
  bool same = true;
  std::vector<int> grow;
  for (int p : {0, 1, 2, 8, 9, 10, 6, 14}) {
    grow.push_back(p);
    now = shapesOf(grow, 8, 8);
    keepIds(was, now, next);
    if (!first) first = now[0].id;
    same &= now[0].id == first;
    was = now;
  }
  ok(same && now.size() == 2 && now[1].id != first, "a shape keeps its number while it grows");
}

// ---- made-up songs and players
struct Rng { std::mt19937 g; double u() { return std::uniform_real_distribution<>()(g); } double n(double s) { return std::normal_distribution<>(0, s)(g); } int i(int n) { return (int)(g() % (unsigned)n); } };
struct Made { Section s; std::vector<int> voice; /* of each slice */ int voices = 0; };

static Made song(Rng& r, int bars, double bpm) {
  Made m;
  m.s.len = bars * 4; m.s.bpm = bpm;
  const double prob[6][4] = {{.95, .05, .15, .05}, {.03, .03, .06, .03}, {.6, .4, .9, .4}, {.2, .25, .2, .3}, {.05, .02, .05, .05}, {.05, .1, .1, .2}};
  int id = 100;
  auto put = [&](int step, int stem, int kind, int note, int voice) { m.s.slices.push_back({id++, stem, kind, note, step / 4., .25, 1}); m.voice.push_back(voice); };
  for (int k = 0; k < 6; ++k) {
    bool on[32];
    const double x = .6 + .7 * r.u();
    int n = 0;
    for (int i = 0; i < 32; ++i) n += on[i] = r.u() < prob[k][i % 4] * x || (k == 1 && i % 8 == 4);
    if (!n) on[r.i(32)] = true;
    for (int i = 0; i < bars * 16; ++i) if (on[i % 32]) put(i, 0, k, -1, k);
  }
  const int notes[4] = {41, 44, 46, 48};
  for (int t = 1; t < 3; ++t) {
    int at[32];
    for (int& a : at) a = r.u() < .35 ? r.i(4) : -1;
    for (int k = 0; k < 4; ++k) at[r.i(8) * 4 + k] = k;
    for (int i = 0; i < bars * 16; ++i) if (at[i % 32] >= 0) put(i, t, 6 + t, notes[at[i % 32]] + 12 * t, 6 + (t - 1) * 4 + at[i % 32]);
  }
  m.voices = 14;
  return m;
}
struct Player { std::map<int, int> pad; /* voice -> pad */ std::vector<Hit> hits; };
static Player player(Rng& r, const Made& m, int beats, double slop) {  // six drums in a block, four pads on the right for the bass or the lead
  Player p;
  int six[6] = {0, 1, 2, 8, 9, 10}, four[4] = {6, 14, 22, 30};
  std::shuffle(six, six + 6, r.g); std::shuffle(four, four + 4, r.g);
  const int mel = 6 + 4 * r.i(2);
  for (int i = 0; i < 6; ++i) p.pad[i] = six[i];
  for (int i = 0; i < 4; ++i) p.pad[mel + i] = four[i];
  const double sec = 60 / m.s.bpm, late = r.n(.02) * slop;
  for (int round = 0; round * m.s.len < beats; ++round)
    for (size_t i = 0; i < m.s.slices.size(); ++i) {
      const double at = round * m.s.len + m.s.slices[i].at;
      const auto k = p.pad.find(m.voice[i]);
      if (at >= beats || k == p.pad.end()) continue;
      if (r.u() > .06 * slop) p.hits.push_back({k->second, at + (late + r.n(.016) * slop) / sec, 1});
      if (r.u() < .05 * slop) p.hits.push_back({k->second, r.u() * beats, 1});
    }
  std::sort(p.hits.begin(), p.hits.end(), [](auto& a, auto& b) { return a.at < b.at; });
  return p;
}
static std::set<double> rhythm(const Made& m, int stem, int kind, int note, double beats) {
  std::set<double> s;
  for (auto& x : m.s.slices) if (x.at < beats && x.stem == stem && (kind < 0 || x.kind == kind) && (note < 0 || x.note == note)) s.insert(x.at);
  return s;
}

static void links(int songs) {
  std::printf("\npads that were hit and got the right sound, %d made-up songs each\n", songs);
  Rng r{std::mt19937(7)};
  const double need[2][3] = {{98, 99, 99}, {92, 95, 98}};
  double ms = 0, most = 0;
  int runs = 0;
  for (int slop = 1; slop <= 2; ++slop)
    for (int k = 0; k < 3; ++k) {
      const int bars = 2 << k;
      int right = 0, n = 0;
      for (int q = 0; q < songs; ++q) {
        const Made m = song(r, 4, 90 + r.i(70));
        const Player p = player(r, m, bars * 4, slop);
        const auto t0 = std::chrono::steady_clock::now();
        const Learned l = learn(m.s, p.hits, 8, 8);
        const double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ms += t; most = std::max(most, t); ++runs;
        for (auto& [voice, pad] : p.pad) {
          const Link* a = l.of(pad);
          if (!a) continue;
          ++n;
          const Slice* w = nullptr;
          for (size_t i = 0; i < m.voice.size(); ++i) if (m.voice[i] == voice) { w = &m.s.slices[i]; break; }
          // two sounds with the very same rhythm can be told apart by nobody
          right += a->stem >= 0 && rhythm(m, a->stem, a->kind, a->note, bars * 4) == rhythm(m, w->stem, w->kind, w->note, bars * 4);
        }
      }
      const double pc = 100. * right / n;
      ok(pc >= need[slop - 1][k], std::string(slop == 1 ? "tight" : "loose") + ", " + std::to_string(bars) + " bars: " + num(pc) + " %");
    }
  std::printf("     learning takes %s ms, at most %s ms\n", num(ms / runs, 2).c_str(), num(most, 2).c_str());
}

static void replay(int songs) {
  std::printf("\nreplay\n");
  Rng r{std::mt19937(11)};
  int whole = 0, inPlace = 0, twice = 0, all = 0, sloppy = 0, sloppyAll = 0, nothing = 0;
  double wait = 0;
  for (int q = 0; q < songs; ++q) {
    const Made m = song(r, 4, 90 + r.i(70));
    const Player p = player(r, m, 32, 0);
    Table t(m.s, learn(m.s, p.hits, 8, 8), {}, 8, 8);
    // the same again: with what plays on by itself, every slice of the song once, at its own place
    std::map<int, int> heard;
    for (int id : t.backing()) heard[id] += 1;
    bool place = true;
    std::map<int, double> at;
    for (auto& s : m.s.slices) at[s.id] = s.at;
    for (auto& h : p.hits) {
      if (h.at >= m.s.len) break;
      const Plays y = t.hit(h.pad, h.at);
      for (int i = 0; i < y.n; ++i) ++heard[y.play[(size_t)i].slice], place &= std::fabs(h.at + y.play[(size_t)i].after - at[y.play[(size_t)i].slice]) < 1e-9;
    }
    bool once = heard.size() == m.s.slices.size();
    for (auto& [id, n] : heard) once &= n == 1;
    whole += once; inPlace += place; ++all;
    // a human plays it again: early hits wait when the player is pulled to the song
    const Player h = player(r, m, 32, 1);
    Table t2(m.s, learn(m.s, h.hits, 8, 8), {}, 8, 8);
    for (auto x : h.hits) {
      const Plays y = t2.hit(x.pad, x.at, 1);
      ++sloppyAll;
      sloppy += y.kind == Plays::Song;
      nothing += y.kind == Plays::Nothing;
      if (y.kind == Plays::Song && x.at < y.place) wait = std::max(wait, std::fabs(x.at + y.play[0].after - y.place));
    }
    twice += t.hit(p.hits[0].pad, 32 + p.hits[0].at).kind == Plays::Song && t.hit(p.hits[0].pad, 32 + p.hits[0].at).kind == Plays::Variation;
  }
  ok(whole == all, "the same pads again: every slice sounds exactly once in " + std::to_string(whole) + " of " + std::to_string(all) + " songs");
  ok(inPlace == all, "and at its own place in " + std::to_string(inPlace));
  ok(twice == all, "a pad hit twice for one moment gives a variation the second time");
  ok(sloppy > .93 * sloppyAll, "played by a human: " + num(100. * sloppy / sloppyAll) + " % of the hits are the song, the rest variations");
  ok(!nothing, "no hit on a linked pad is silent");
  ok(wait < 1e-9, "fully pulled to the song, an early hit sounds at its place");

  // free pads: variations, always of a sound the song has at that place
  const Made m = song(r, 4, 120);
  const Player p = player(r, m, 32, 1);
  const Learned l = learn(m.s, p.hits, 8, 8);
  std::vector<Vary> v;
  for (auto& s : m.s.slices) for (int k = 0; k < 3; ++k) v.push_back({s.id * 10 + k, s.id, .2f + .3f * (float)k});
  Table t(m.s, l, v, 8, 8);
  int led = 0, bad = 0;
  for (int pad = 0; pad < 64; ++pad) {
    if (t.leads(pad) < 0) continue;
    ++led;
    for (double b = 0; b < 16; b += .37) { const Plays y = t.hit(pad, b); bad += y.kind != Plays::Variation || y.play[0].vary / 10 != y.play[0].slice; }
  }
  ok(led >= 10 && !bad, std::to_string(led) + " free pads beside the shapes play variations");
  const auto t0 = std::chrono::steady_clock::now();
  int sum = 0;
  for (int i = 0; i < 1000000; ++i) sum += t.hit(i % 64, i * .013, .5f).n;
  const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 1e6;
  ok(ns < 2000, "a hit is looked up in " + num(ns, 0) + " ns" + (sum ? "" : "?"));
  ok(learn(m.s, {}, 8, 8).links.empty() && Table(Section{}, Learned{}, {}, 8, 8).hit(3, 1).kind == Plays::Nothing, "nothing played, nothing linked");
}

// a player whose speed goes along `bpm(beat)`, with a hit on each eighth; the song follows. Returns ms between the song and the finger
struct Run { double typical = 0, worst = 0, wobble = 0, end = 0, lag = 0; };
static Run follow(const std::function<double(double)>& bpm, float f, double jitter, unsigned seed, double beats = 64, double from = 8, double nominal = 124) {
  Rng r{std::mt19937(seed)};
  FollowYou y;
  y.start(0, nominal); y.fader(f);
  const double dt = 128 / 48000.;
  double mine = 0, next = .5, nextAt = .5;
  std::vector<double> err, rate;
  double t = 0, due = -1;
  (void)nextAt;
  while (mine < beats) {
    const double b = bpm(mine) / 60;
    if (due < 0 && mine + b * .1 >= next) due = t + (next - mine) / b + r.n(jitter);  // the finger is on its way
    if (due >= 0 && t >= due) {
      y.hit(next, 1, 0, t - due);
      if (next > from) err.push_back((y.beat() - next) / b * 1000);
      next += .5; due = -1;
    }
    mine += b * dt; t += dt;
    y.go(dt);
    if (mine > from) rate.push_back(y.bpm() / bpm(mine));
  }
  Run o;
  double m = 0;
  for (double e : err) m += e;
  m /= (double)err.size(); o.lag = m;
  for (double& e : err) e = std::fabs(e);
  std::sort(err.begin(), err.end());
  o.typical = err[err.size() / 2]; o.worst = err.back(); o.end = y.bpm();
  double a = 0, c = 0;
  for (double x : rate) a += x;
  a /= (double)rate.size();
  for (double x : rate) c += (x - a) * (x - a);
  o.wobble = 100 * std::sqrt(c / (double)rate.size());
  return o;
}
static Run middle(const std::function<double(double)>& bpm, float f, double jitter, double beats = 64, double from = 8) {
  Run o;
  const int N = 40;
  for (int k = 1; k <= N; ++k) {
    const Run r = follow(bpm, f, jitter, (unsigned)k, beats, from);
    o.typical += r.typical / N; o.worst = std::max(o.worst, r.worst); o.wobble += r.wobble / N; o.end += r.end / N; o.lag += r.lag / N;
  }
  return o;
}
static std::string say(const Run& r) { return "typically " + num(r.typical) + " ms apart, at worst " + num(r.worst) + ", speed wobbles " + num(r.wobble, 2) + " %, ends at " + num(r.end); }

static void following() {
  std::printf("\nthe song follows the player, 40 made-up players each, 10 ms loose\n");
  auto steady = [](double) { return 124.; };
  auto slower = [](double b) { return b < 16 ? 124. : b < 48 ? 124 - 24 * (b - 16) / 32 : 100.; };
  auto other = [](double) { return 112.; };
  auto sudden = [](double b) { return b < 24 ? 124. : 110.; };
  Run r = middle(steady, 1, .010);
  ok(r.typical < 9 && r.wobble < 1 && std::fabs(r.end - 124) < 2, "steady: " + say(r));
  r = middle(slower, 1, .010);
  ok(r.typical < 17 && r.worst < 80 && std::fabs(r.end - 100) < 2, "124 down to 100 over 8 bars: " + say(r));
  r = middle(other, 1, .010, 64, 16);
  ok(r.typical < 12 && std::fabs(r.end - 112) < 2, "starts at 112 where the song is 124: " + say(r));
  r = middle(sudden, 1, .010, 64, 32);
  ok(r.typical < 12 && std::fabs(r.end - 110) < 2, "suddenly 110, two bars later: " + say(r));
  r = middle(slower, 0, .010);
  ok(std::fabs(r.end - 124) < 1e-6, "fader at 0: the song keeps 124 whatever is played");
  const Run full = middle(steady, 1, .010), half = middle(steady, .5f, .010), past = middle(steady, 1.6f, .002);
  ok(half.wobble < full.wobble, "half way: the song gives in less (" + num(half.wobble, 2) + " % against " + num(full.wobble, 2) + ")");
  const Run perfect = middle(steady, 1, .0);
  ok(perfect.wobble < .05, "a perfect player at 1: the song stands still (" + num(perfect.wobble, 3) + " %)");
  ok(past.wobble > .4 && past.wobble < 3 && past.worst < 90, "past 1, nearly perfect playing gets life: " + say(past));
  const auto a = FollowYou::joined(.3f), b = FollowYou::joined(1.5f);
  ok(std::fabs(a.you - .7f) < 1e-6 && std::fabs(a.song - .3f) < 1e-6 && b.you == 0 && b.song == 1.5f, "one fader moves both halves");
  // silence, nonsense and doubles do no harm
  FollowYou y;
  y.start(0, 120); y.fader(1);
  for (int i = 0; i < 40000; ++i) y.go(128 / 48000.);
  ok(std::fabs(y.bpm() - 120) < .01, "nobody plays: the song goes on at its speed");
  Rng q{std::mt19937(5)};
  bool fine = true;
  double last = y.beat();
  for (int i = 0; i < 200000; ++i) {
    if (q.u() < .02) y.hit(y.beat() + q.n(1.5), q.u());
    y.fader((float)(q.u() * 2));
    y.go(128 / 48000.);
    fine &= std::isfinite(y.beat()) && y.beat() > last && y.bpm() < 270;
    last = y.beat();
  }
  ok(fine, "random hits and a wild fader: the song only ever goes forward");
}

int main(int argc, char** argv) {
  int songs = 200;
  for (int i = 1; i + 1 < argc; ++i) if (!std::strcmp(argv[i], "--songs")) songs = std::atoi(argv[i + 1]);
  shapes();
  links(songs);
  replay(songs);
  following();
  std::printf("\n%d checks, %d failed\n", gAll, gBad);
  return gBad ? 1 : 0;
}
