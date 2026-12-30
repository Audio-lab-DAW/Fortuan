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
#include "perform/stage.h"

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

// A player who listens: every stroke leans on what is heard, and in time the player's own speed does too. The song follows the player at the
// same moment. told: how late the app thinks the hands are, against how late they are (20 ms early). Speed after three minutes.
static void same() {
  Section s;
  s.len = 16; s.bpm = 124;
  for (int i = 0; i < 32; ++i) s.slices.push_back({i, 0, i % 4 == 2 ? 1 : i % 2 ? 2 : 3, -1, i * .5, .5, 1}), s.slices.push_back({100 + i, 1, 6, -1, i * .5, .5, 1});
  std::vector<Hit> h;
  for (auto& x : s.slices) h.push_back({x.stem ? 20 : x.kind, x.at, 1});
  const auto l = learn(s, h, 8, 8);
  const Link* k = l.of(20);
  ok(k && k->stem == 1 && k->slices.size() == 32, "a synth with the rhythm of all the drums is the synth, once the drums have their pads");
}
static double together(double told, double latency, unsigned seed) {
  FollowYou y;
  y.start(0, 124); y.fader(1);
  Rng g{std::mt19937(seed)};
  const double dt = 64 / 44100., ahead = -.02;
  double t = 0, own = 30 / 124., next = own + ahead, bpm = 0;
  int k = 1, m = 0;
  for (; t < 180; t += dt) {
    if (next < t + dt) {
      const double at = k++ * .5, off = next - ahead - (t + (at - y.beat()) * 60 / y.bpm() + latency);
      y.hit(at, 1, told);
      own -= .05 * off; next += own - .3 * off + g.n(.008);
    }
    y.go(dt);
    if (t > 170) bpm += y.bpm(), ++m;
  }
  return bpm / m;
}

static void following() {
  std::printf("\nthe song follows the player, 40 made-up players each, 10 ms loose\n");
  auto steady = [](double) { return 124.; };
  auto slower = [](double b) { return b < 16 ? 124. : b < 48 ? 124 - 24 * (b - 16) / 32 : 100.; };
  auto other = [](double) { return 112.; };
  auto sudden = [](double b) { return b < 24 ? 124. : 110.; };
  Run r = middle(steady, 1, .010);
  ok(r.typical < 9 && r.wobble < 1 && std::fabs(r.end - 124) < 2, "steady: " + say(r));
  r = middle(slower, 1, .010);
  ok(r.typical < 26 && r.worst < 95 && std::fabs(r.end - 100) < 2, "124 down to 100 over 8 bars: " + say(r));
  r = middle(other, 1, .010, 64, 16);
  ok(r.typical < 12 && std::fabs(r.end - 112) < 2, "starts at 112 where the song is 124: " + say(r));
  r = middle(sudden, 1, .010, 64, 32);
  ok(r.typical < 12 && std::fabs(r.end - 110) < 2, "suddenly 110, two bars later: " + say(r));
  r = middle(slower, 0, .010);
  ok(std::fabs(r.end - 124) < 1e-6, "fader at 0: the song keeps 124 whatever is played");
  const Run full = middle(steady, 1, .010), half = middle(steady, .5f, .010), past = middle(steady, 1.6f, .002);
  ok(half.wobble < full.wobble, "half way: the song gives in less (" + num(half.wobble, 2) + " % against " + num(full.wobble, 2) + ")");
  for (double told : {-.02, -.01}) for (double latency : {0., .01}) {
    double low = 999, high = 0;
    for (unsigned i = 1; i <= 20; ++i) { const double b = together(told, latency, i); low = std::min(low, b); high = std::max(high, b); }
    ok(low > 124 * .93 && high < 124 * 1.12, "two who listen to each other for 3 minutes, hands judged " + num((told + .02 - latency) * 1000, 0) + " ms wrong: 124 stays " + num(low) + " to " + num(high));
  }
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

// ---- the sound ----------------------------------------------------------------------------------------------------------------------
// 16 beats at 120: drums of noise (four to the beat, one pad per kind), a bass of notes that swell and go, a tone that never stops
struct Loop { std::shared_ptr<Stems> a; Section s; std::vector<Vary> v; };
static Loop made(bool drums, bool bass, bool tone) {
  Loop m;
  const double R = 44100, fpb = R / 2, w = 2 * 3.14159265358979 / R;
  m.a = std::make_shared<Stems>();
  Stems& a = *m.a;
  a.rate = R; a.frames = (long long)(16 * fpb); a.lead = 132; a.seamless = true;
  m.s.len = 16; m.s.bpm = 120;
  std::mt19937 g(3);
  std::uniform_real_distribution<float> u(-1, 1);
  const size_t N = (size_t)a.frames;
  int id = 0, stem = 0;
  auto cut = [&](const std::vector<float>& x, long long from, long long to, float gain) {  // a variation: between the ends it is louder or softer
    Sound o;
    const long long n = to - from;
    for (long long i = 0; i < n; ++i) {
      const float e = std::sin(3.14159265f * (float)i / (float)(n - 1));
      o.l.push_back(x[(size_t)((from - a.lead + i + a.frames) % a.frames)] * (1 + (gain - 1) * e * e));
    }
    return o;
  };
  if (drums) {
    Sound x; x.l.assign(N, 0); x.r.assign(N, 0);
    for (int i = 0; i < 64; ++i) {
      const int kind = i % 8 == 0 || i % 16 == 14 ? 0 : i % 8 == 4 || i % 16 == 11 ? 1 : 2;  // no drum has the rhythm of a bass note
      const long long at = std::llround(i * fpb / 4), to = std::llround((i + 1) * fpb / 4);
      for (long long k = at; k < to; ++k) { const float e = .3f * std::exp(-(float)(k - at) / (kind == 2 ? 600.f : 2500.f)); x.l[(size_t)k] = u(g) * e; x.r[(size_t)k] = u(g) * e; }
      m.s.slices.push_back({id++, stem, kind, -1, i / 4., .25, 1});
    }
    a.stem.push_back(x); ++stem;
  }
  if (bass) {
    Sound x; x.l.assign(N, 0);
    for (int i = 0; i < 32; ++i) {
      const long long at = std::llround(i * fpb / 2), to = std::llround((i + 1) * fpb / 2);
      const int note = 40 + (i % 4) * 3;
      const double P = std::round(R / (440 * std::pow(2, (note - 69) / 12.)));  // whole samples: the held part closes
      for (long long k = at; k < to; ++k) { const double t = (double)(k - at) / (double)(to - at), e = std::min({1., t / .1, (1 - t) / .1}); x.l[(size_t)k] = (float)(.3 * e * std::sin(2 * 3.14159265358979 * (double)(k - at) / P)); }
      a.holds.push_back({id, a.lead + (int)(3 * P) + 1200, a.lead + (int)(3 * P) + 1200 + (int)(10 * P), true});
      m.s.slices.push_back({id, stem, 5, note, i / 2., .5, 1});
      for (int q = 0; q < 2; ++q) {
        const int vid = 1000 + (int)m.v.size();
        a.varied.push_back({vid, cut(x.l, at, to, q ? 0 : .5f)});
        m.v.push_back({vid, id, q ? .7f : .2f});
      }
      ++id;
    }
    a.stem.push_back(x); ++stem;
  }
  if (tone) {
    Sound x;
    for (size_t k = 0; k < N; ++k) x.l.push_back((float)(.25 * std::sin(w * 220 * (double)k)));  // 8 s: closes by itself
    a.stem.push_back(x);
  }
  return m;
}
struct Out { std::vector<float> l, r; };
// plays `beats` of the song; when: (the song's or the player's) seconds at which a pad is struck
static Out perform(Stage& st, double seconds, std::vector<std::pair<double, int>> when, unsigned blocks = 1) {
  Out o;
  std::sort(when.begin(), when.end());
  std::mt19937 g(blocks);
  const size_t n = (size_t)(seconds * 44100);
  o.l.assign(n, 0); o.r.assign(n, 0);
  size_t k = 0;
  for (size_t at = 0; at < n;) {
    const size_t b = std::min<size_t>(n - at, blocks ? 1 + g() % 700 : 256);
    for (; k < when.size(); ++k) { const long long f = std::llround(when[k].first * 44100) - (long long)at; if (f >= (long long)b) break; st.hit(when[k].second, (int)f); }
    st.render(&o.l[at], &o.r[at], (int)b);
    at += b;
  }
  return o;
}
static std::vector<float> sum(const Stems& a, bool right) {
  std::vector<float> o((size_t)a.frames);
  for (auto& s : a.stem) for (size_t i = 0; i < o.size(); ++i) o[i] += right && !s.r.empty() ? s.r[i] : s.l[i];
  return o;
}
// a stem that begins with a finger comes in within half a millisecond: from there on it is compared
static long long differ(const Out& o, const Stems& a, size_t from = 0) {
  const auto l = sum(a, false), r = sum(a, true);
  long long n = 0;
  for (size_t i = from; i < o.l.size(); ++i) n += o.l[i] != l[i % l.size()] || o.r[i] != r[i % r.size()];
  return n;
}
static double step(const std::vector<float>& x) { double m = 0; for (size_t i = 2; i < x.size(); ++i) m = std::max(m, std::fabs((double)x[i] - 2 * x[i - 1] + x[i - 2])); return m; }

static std::vector<std::unique_ptr<Set>> gKeep;
static void sound() {
  std::printf("\nthe sound\n");
  const Loop m = made(true, true, true);
  const Learned none;
  auto free = Set::make(m.a, m.s, none, m.v, 8, 8);
  Stage st;
  st.start(free.get()); st.fader(1);
  long long d = differ(perform(st, 24, {}), *m.a);
  ok(d == 0, "nobody plays: three rounds are the original, " + std::to_string(d) + " samples differ");

  // the player: one pad for each drum, one for each bass note
  auto padOf = [](const Slice& s) { return s.stem == 0 ? s.kind : 8 + (s.note - 40) / 3; };
  std::vector<Hit> hits;
  std::vector<std::pair<double, int>> when;
  for (auto& s : m.s.slices) { hits.push_back({padOf(s), s.at, 1}); for (int r = 0; r < 3; ++r) when.push_back({(s.at + 16 * r) * .5, padOf(s)}); }
  const Learned l = learn(m.s, hits, 8, 8);
  auto set = Set::make(m.a, m.s, l, m.v, 8, 8);
  size_t taken = 0;
  for (auto& g : set->segs) taken += g.taken;
  ok(taken == m.s.slices.size(), "the pads take all " + std::to_string(taken) + " slices");
  for (float f : {0.f, 1.f}) {
    st.start(set.get()); st.fader(f);
    d = differ(perform(st, 24, when), *m.a, 48);
    ok(d == 0, "the same pads at the same moments, fader " + num(f, 0) + ": the original, " + std::to_string(d) + " samples differ");
  }
  auto loose = when;
  Rng q{std::mt19937(8)};
  for (auto& w : loose) w.first = std::max(0., w.first + (q.u() - .5) * .0006);
  st.start(set.get()); st.fader(0);
  d = differ(perform(st, 24, loose), *m.a, 48);
  ok(d == 0, "each 0.3 ms off: still the original, " + std::to_string(d) + " samples differ");
  auto fewer = when;
  fewer.erase(std::remove_if(fewer.begin(), fewer.end(), [](auto& w) { return w.second < 8; }), fewer.end());
  st.start(set.get()); st.fader(0);
  const Out quiet = perform(st, 8, fewer);
  double left = 0;
  const auto bt = sum(*made(false, true, true).a, false);
  for (size_t i = 48; i < quiet.l.size(); ++i) left = std::max(left, std::fabs((double)quiet.l[i] - bt[i % bt.size()]));
  ok(left < 1e-6, "a part the pads took is silent when nobody plays it");

  // the song plays a part until its pad is touched, and again when the pad is left alone
  st.rescue(true);
  st.start(set.get()); st.fader(0);
  d = differ(perform(st, 24, {}), *m.a);
  ok(d == 0, "hands off, the song plays the parts of the pads too: " + std::to_string(d) + " samples differ");
  auto later = when;
  later.erase(std::remove_if(later.begin(), later.end(), [](auto& w) { return w.first < 8 || w.first >= 12; }), later.end());
  st.start(set.get()); st.fader(0);
  const Out back = perform(st, 24, later);
  d = 0;
  const auto whole = sum(*m.a, false);
  for (size_t i = 0; i < back.l.size(); ++i) if (i < 44100 * 12 || i > 44100 * 20) d += back.l[i] != whole[i % whole.size()];
  ok(d == 0, "hands on for two bars and off again: no sample differs, but for the pause before the song takes over");
  st.rescue(false);
  st.strict(true);
  st.start(set.get()); st.fader(0);
  const auto early = st.hit(1, 2000);  // the snare, far from any of its beats
  ok(early.kind == Plays::Nothing && early.slice < 0 && st.hit(1, 22050).kind == Plays::Song, "strict: a pad away from its moments plays nothing");
  st.strict(false);

  // a struck pad sounds at once
  st.start(set.get()); st.fader(1);
  Loop alone = made(true, false, false);
  std::vector<Hit> dh;
  for (auto& s : alone.s.slices) dh.push_back({s.kind, s.at, 1});
  auto ds = Set::make(alone.a, alone.s, learn(alone.s, dh, 8, 8), {}, 8, 8);
  st.start(ds.get()); st.fader(1);
  const Out one = perform(st, 2, {{.5123, 1}});
  size_t first = 0;
  while (first < one.l.size() && one.l[first] == 0) ++first;
  ok(std::llabs((long long)first - std::llround(.5123 * 44100)) <= 1, "a pad sounds at the sample it is struck");

  // the song follows a player who slows down, and one who hurries
  const Loop t = made(false, true, true), tone = made(false, false, true), low = made(false, true, false);
  for (double to : {100., 138.}) {
    auto play = [&](const Loop& w, bool byHand, Stage& s, double& worst) {
      std::vector<Hit> h;
      for (auto& x : w.s.slices) h.push_back({padOf(x) + (w.a->stem.size() == 1 ? 8 : 0), x.at, 1});
      auto z = Set::make(w.a, w.s, byHand ? learn(w.s, h, 8, 8) : none, w.v, 8, 8);
      s.start(z.get()); s.fader(1);
      Out o; o.l.assign(1, 0); o.r = o.l;
      // hands at every half beat, on the player's own clock; without hands the song still follows them
      double beat = 0;
      size_t k = 0;
      worst = 0;
      while (beat < 64) {
        const double bpm = beat < 8 ? 120 : beat < 40 ? 120 + (to - 120) * (beat - 8) / 32 : to;
        const int n = 64;
        if (byHand) {
          const Slice& x = w.s.slices[k % w.s.slices.size()];
          const double at = x.at + 16. * (double)(k / w.s.slices.size()), f = (at - beat) * 60 / bpm * 44100;
          if (f < n) { s.hit(h[k % h.size()].pad, std::max(0, (int)f)); ++k; }
        }
        o.l.resize(o.l.size() + n); o.r.resize(o.l.size());
        s.render(&o.l[o.l.size() - n], &o.r[o.l.size() - n], n);
        beat += bpm / 60 * n / 44100;
        if (beat > 44) worst = std::max(worst, std::fabs(s.beat() - beat) * 60 / bpm * 1000);
      }
      gKeep.push_back(std::move(z));  // the stage still looks at it
      return o;
    };
    Stage s;
    double off;
    const Out o = play(t, true, s, off);
    ok(off < 40 && std::fabs(s.bpm() - to) < 2.5, "120 to " + num(to, 0) + " with the hands: the song is at " + num(s.bpm()) + ", at most " + num(off) + " ms from them");
    const double was = step(sum(*t.a, false)), is = step(o.l);
    ok(is < was + .012, "  no clicks: sharpest step " + num(is, 4) + " (the original " + num(was, 4) + "), held " + std::to_string(s.holds()) + ", spliced " + std::to_string(s.splices()));
    ok(to > 120 || s.holds() > 10, "  the bass is held when the song is slower");
    ok(s.splices() > 5, "  the long tone is spliced");
    // its pitch: the bass has no sound over its own; take the tone alone, at the speed the hands would give
    Stage p;
    auto z = Set::make(tone.a, tone.s, none, {}, 8, 8);
    p.start(z.get());
    Out y; y.l.assign(44100 * 20, 0); y.r = y.l;
    for (size_t i = 0; i < y.l.size(); i += 100) { p.push(to); p.render(&y.l[i], &y.r[i], 100); }
    int up = 0;
    size_t a = 0, b = 0;
    for (size_t i = 1; i < y.l.size(); ++i) if (y.l[i - 1] < 0 && y.l[i] >= 0) { if (!up) a = i; b = i; ++up; }
    const double hz = (up - 1) * 44100. / (double)(b - a);
    ok(std::fabs(1200 * std::log2(hz / 220)) < 6 && std::fabs(p.beat() - 20 * to / 60) < 1, "  the long tone keeps its pitch: " + num(1200 * std::log2(hz / 220), 2) + " cents at " + num(to, 0));
  }

  // hands on everything, at random
  st.start(set.get());
  std::vector<std::pair<double, int>> wild;
  for (int i = 0; i < 6000; ++i) wild.push_back({q.u() * 60, (int)(q.u() * 64)});
  st.fader(1.4f);
  const auto t0 = std::chrono::steady_clock::now();
  const Out w = perform(st, 60, wild);
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  bool fine = true;
  float top = 0;
  for (size_t i = 0; i < w.l.size(); ++i) fine &= std::isfinite(w.l[i]) && std::isfinite(w.r[i]), top = std::max({top, std::fabs(w.l[i]), std::fabs(w.r[i])});
  ok(fine && top <= 1 && st.lost() == 0, "6000 hits at random in a minute: finite, top " + num(top, 3) + ", none lost");
  std::printf("     a minute of sound took %.0f ms (%.2f %% of a core)\n", ms, ms / 600);
  std::vector<float> rest(44100), rest2(44100);
  auto gone = Set::make(alone.a, alone.s, learn(alone.s, dh, 8, 8), {}, 8, 8);
  st.start(gone.get());
  for (int i = 0; i < 20; ++i) st.hit(i % 3, i * 90);
  st.render(rest.data(), rest2.data(), 44100);
  ok(st.voices() == 0, "hands off: a second later nothing hangs");
  // too loud: turned down, never cut off; and all the way back
  auto big = std::make_shared<Stems>(*tone.a);
  for (size_t i = 0; i < 40000; ++i) big->stem[0].l[i] *= 6;
  auto bs = Set::make(big, tone.s, none, {}, 8, 8);
  st.start(bs.get()); st.fader(0);
  const Out b = perform(st, 8, {});
  float bt2 = 0;
  for (float x : b.l) bt2 = std::max(bt2, std::fabs(x));
  bool same = true;
  for (size_t i = 44100 * 4; i < 44100 * 8; ++i) same &= b.l[i] == big->stem[0].l[i];
  ok(bt2 <= 1.0001f && same, "six times too loud: never over full scale, later exactly the original again");
  ok(!Set::make(nullptr, m.s, none, {}, 8, 8) && !Set::make(std::make_shared<Stems>(), m.s, none, {}, 8, 8), "stems that do not fit are refused");
}

int main(int argc, char** argv) {
  int songs = 200;
  for (int i = 1; i + 1 < argc; ++i) if (!std::strcmp(argv[i], "--songs")) songs = std::atoi(argv[i + 1]);
  shapes();
  links(songs);
  replay(songs);
  same();
  following();
  sound();
  std::printf("\n%d checks, %d failed\n", gAll, gBad);
  return gBad ? 1 : 0;
}
