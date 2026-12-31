// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Limiter over a whole song (song/limiter_measure.h): the map, the artifacts, Learn and Fix.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include "json.h"
#include "song/limiter_measure.h"

using namespace fn;
using namespace fn::song::lim;
namespace {
int fails = 0;
void check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); fails += !ok; }
fm::Value dials(const std::string& s) { fm::Value v; std::string e; fm::json::read(s, v, e); return v; }
std::string n2(double v) { char b[32]; std::snprintf(b, sizeof b, "%.2f", v); return b; }
// a soft part and a loud one, 24 s each: a kick with a tail, a bass, hats
std::shared_ptr<Input> tune() {
  const double sr = 48000;
  std::vector<float> L((size_t)(48 * sr)), R(L.size());
  uint32_t z = 1;
  double was = 0;
  for (size_t i = 0; i < L.size(); ++i) {
    const double t = (double)i / sr, k = std::fmod(t, .5), h = std::fmod(t + .25, .5), on = t < 24 ? .25 : 1;
    z = z * 1664525u + 1013904223u;
    const double w = (double)z / 4294967296.0 * 2 - 1, hi = w - was;
    was = w;
    const double v = on * (.7 * std::sin(6.2832 * (50 * k + 8 * (1 - std::exp(-k * 40)))) * std::exp(-k * 9) + .2 * std::sin(6.2832 * 110 * t) + .12 * hi * std::exp(-h * 40));
    L[i] = (float)v;
    R[i] = (float)(v * .95);
  }
  return read(std::move(L), std::move(R), sr);
}
}  // namespace

int main() {
  const auto in = tune();
  check(std::fabs(in->seconds() - 48) < 1e-6 && in->peak.size() == (size_t)kCols, "the song is read");
  check(in->peak[500] > 3 * in->peak[100], "its loud half is louder in the picture");
  check(in->low[500] > in->high[500], "and mostly bass");
  auto whole = [&](double g, const char* alg = "own", double sty = 0) {
    return std::vector<Part>{{0, 48, "", dials("{\"gain\":" + n2(g) + ",\"ceil\":-1,\"alg\":\"" + alg + "\",\"sty\":" + n2(sty) + "}")}};
  };
  const Map m0 = run(*in, whole(0)), m9 = run(*in, whole(9));
  const auto t0 = std::chrono::steady_clock::now();
  const Map mV = run(*in, whole(9, "velvet"));
  std::printf("     48 s of song in %.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  check(m0.ok && worst(m0).v < .5, "without a push nothing suffers (" + n2(worst(m0).v) + ")");
  check(std::fabs(m0.lufs - in->lufs) < .3, "and it stays as loud (" + n2(m0.lufs) + " / " + n2(in->lufs) + ")");
  check(m9.lufs > in->lufs + 4 && worst(m9).v > worst(m0).v + .3, "pushed by 9 dB it is louder (" + n2(m9.lufs) + ") and pays for it (" + n2(worst(m9).v) + ")");
  check(worst(m9).slice >= 24, "in its loud half");
  float top = 0;
  for (float v : m9.out) top = std::max(top, v);
  check(top <= std::pow(10, -1 / 20.0) + 1e-5, "nothing leaves over the ceiling");
  check(m9.cut[0][500] + m9.cut[1][500] + m9.cut[2][500] > 2 && m9.cut[0][100] + m9.cut[1][100] + m9.cut[2][100] < .3, "the stages work in the loud half only");
  check(mV.ok && mV.lufs > in->lufs + 3, "a character is measured, too");
  // two sections
  std::vector<Part> two{{0, 24, "a", whole(9)[0].p}, {24, 48, "b", whole(0)[0].p}};
  const Map mt = run(*in, two);
  check(mt.parts.size() == 2 && std::fabs(mt.parts[1] - mt.parts[0] - 3) < .5, "each section has its own loudness (" + n2(mt.parts[0]) + ", " + n2(mt.parts[1]) + ")");
  check(worst(mt).v < 1.2, "a border with 9 dB between its sides is no pumping (" + n2(worst(mt).v) + ", kind " + std::to_string(worst(mt).kind) + ")");
  two[1].p = fm::objWith(two[1].p, fm::key("alg"), fm::Value::str("velvet"));
  const Map mb = run(*in, two);
  check(mb.ok && worst(mb).v < 1.4, "nor one between two characters (" + n2(worst(mb).v) + ")");
  // Learn
  const auto t1 = std::chrono::steady_clock::now();
  const auto f = learn(*in, whole(0), {0}, {0, 1, 2});
  std::printf("     learned in %.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count());
  check(f.size() == 1 && f[0].gain > .5 && f[0].sty >= 0, "Learn finds a push (+" + n2(f[0].gain) + " dB) and a style (" + n2(f[0].sty) + ")");
  check(worst(run(*in, whole(f[0].gain, "own", f[0].sty))).v < 1.35, "with it the whole song is clean");
  const auto g = learn(*in, two, {0, 1}, {});
  check(g.size() == 2 && g[0].gain <= g[1].gain + 13 && g[0].sty < 0, "per section each gets its own (" + n2(g[0].gain) + ", " + n2(g[1].gain) + ")");
  // Fix
  const std::vector<Part> hard{{0, 24, "a", whole(6)[0].p}, {24, 48, "b", whole(12)[0].p}};
  const double to = fix(*in, hard, 1);
  check(to < 12 && to > 0, "Fix turns the loud section down, from 12 to " + n2(to));
  std::atomic<bool> stop{true};
  check(!run(*in, hard, &stop).ok, "it stops when it is told to");
  std::printf("%s: %d failed\n", fails ? "FAIL" : "ok", fails);
  return fails ? 1 : 0;
}
