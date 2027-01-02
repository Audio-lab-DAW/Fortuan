// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Cicadas (cicad.cpp): in tune with keys and with the song's chords, on the beat, turns, rest, block sizes, sample rates, clicks, cost.
#include <chrono>
#include <complex>
#include <cstdio>
#include "../instrument.h"
using namespace al::inst;
static int good = 0, bad = 0;
static void check(bool ok, const std::string& what, double v = 0) { (ok ? good : bad)++; printf("%s %s (%.4g)\n", ok ? "ok  " : "FAIL", what.c_str(), v); }
constexpr double SR = 48000;
using Txt = std::vector<std::pair<std::string, std::string>>; using Num = std::vector<std::pair<std::string, double>>;
struct Out { std::vector<float> L, R; };
struct Song { double beat = 0, bpm = 120, sr = SR; bool roll = true; };
static al::JValue js(const std::string& t) { al::JValue v; std::string e; al::parseJson(t, v, e); return v; }
static std::unique_ptr<Instrument> make(const Txt& t, const Num& n, const std::string& song = "", double sr = SR) {
    auto i = makeInstrument("cicad"); if (!song.empty()) i->setJson(js(song));
    for (auto& q : t) i->setText(q.first, q.second); for (auto& q : n) i->set(q.first, q.second); i->setTempo(120); i->prepare(sr); return i;
}
static void run(Instrument& i, Out& o, double sec, Song& s, int block = 128) {
    long n = std::lround(sec * s.sr); const double bpf = s.bpm / (60 * s.sr);
    while (n > 0) { const int m = (int)std::min<long>(n, block); const size_t at = o.L.size(); o.L.resize(at + m); o.R.resize(at + m); i.songBeat(s.beat, bpf, s.roll); i.process(&o.L[at], &o.R[at], m); if (s.roll) s.beat += m * bpf; n -= m; }
}
static double tone(const std::vector<float>& x, size_t a, size_t n, double f, double sr = SR) { std::complex<double> s = 0; double w = 0; for (size_t i = 0; i < n; i++) { const double h = .5 - .5 * std::cos(6.283185307 * i / n); s += h * (double)x[a + i] * std::polar(1., -6.283185307 * f * i / sr); w += h; } return 2 * std::abs(s) / w; }
static double rms(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return 10 * std::log10(s / (double)(b - a) + 1e-20); }
static double hz(double m) { return 440 * std::exp2((m - 69) / 12); }
// how much of the sound stands on a pitch class, against all twelve
static double pcShare(const std::vector<float>& x, size_t a, size_t n, int pc, double lo = 700, double hi = 9000) {
    double on = 0, all = 0; for (int m = 60; m < 128; m++) { const double f = hz(m); if (f < lo || f > hi) continue; double e = 0; for (double c = -.3; c <= .3; c += .1) { const double q = tone(x, a, n, hz(m + c)); e += q * q; } all += e; if (m % 12 == pc) on += e; } return on / all;
}
int main() {
    const char* songs[6] = {"hum", "pharaoh", "ticks", "evening", "siren", "rattle"};
    for (const char* s : songs) {
        { auto i = make({{"song", s}, {"rate", "1"}}, {}); Out o; Song S; i->noteOn(0, 60, .8); i->noteOn(0, 67, .8); run(*i, o, 8, S); const double lv = rms(o.L, 96000, o.L.size()); double pk = 0; for (float x : o.L) pk = std::max(pk, (double)std::fabs(x)); check(lv > -36 && lv < -12 && pk < 1.2, std::string(s) + " loudness, dB", lv); printf("      peak %.2f\n", pk);
          i->allNotesOff(); run(*i, o, 6, S); double end = 0; for (size_t k = o.L.size() - 48000; k < o.L.size(); k++) end = std::max(end, (double)std::fabs(o.L[k])); check(end == 0, std::string(s) + " falls silent", end); }
        for (int b : {17, 512}) { Out x, y; for (int w = 0; w < 2; w++) { auto a = make({{"song", s}, {"rate", "1/2"}, {"turn", "wave"}}, {{"chop", 60}, {"tog", 40}}); Song S; S.beat = 3.3; a->noteOn(0, 50, .9); a->noteOn(0, 57, .5); run(*a, w ? y : x, 1.5, S, w ? b : 128); } double d = 0; for (size_t k = 0; k < x.L.size(); k++) d = std::max(d, (double)std::fabs(x.L[k] - y.L[k])); check(d < 1e-5, std::string(s) + " the same in blocks of " + std::to_string(b), d); }
        { auto a = make({{"song", s}}, {{"many", 48}}); a->noteOn(0, 60, .8); Out x; x.L.reserve(300000); x.R.reserve(300000); Song S; const auto t = std::chrono::steady_clock::now(); run(*a, x, 4, S); const double c = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 4 * 100; check(c < 4.5, std::string(s) + " percent of a core, 48 singers", c); }
    }
    const Num flat{{"att", .001}, {"vary", 0}, {"rough", 0}, {"det", 0}, {"haze", 0}, {"space", 0}, {"call", 100}, {"depth", 0}, {"tog", 100}};
    const Txt hum{{"song", "hum"}, {"rate", "1"}};
    // in tune with the key that is held
    for (int note : {55, 60, 64}) { auto i = make(hum, flat); Out o; Song S; i->noteOn(0, note, .8); run(*i, o, 2, S); const double q = pcShare(o.L, 24000, 48000, note % 12); check(q > .55, "held key " + std::to_string(note) + ", share of the sound on its note and its fifth", q); }
    { auto i = make(hum, flat); Out o; Song S; i->noteOn(0, 60, .8); run(*i, o, 2, S); double best = 0, at = 0; for (double m = 103; m < 114; m += .02) { const double q = tone(o.L, 24000, 48000, hz(m)); if (q > best) best = q, at = m; } check(std::fabs(at - 108) < .03, "its loudest tone is C8", at); }
    // in tune with the song's chords: C minor, then F major at beat 4
    { auto i = make(hum, flat, R"({"src":"fit","kp":4095,"kr":-1,"tl":[0,561289,4,2232865]})"); i->setText("plays", "song"); Out o; Song S; run(*i, o, 4, S);   // 0x89089: C D# G twice; F A C = 0x221
      check(rms(o.L, 0, 48000) > -40, "sings by itself while the song plays, dB", rms(o.L, 0, 48000)); }
    // the chords change at beat 4 and end at beat 8: it follows, and stays on the last one
    { auto i = make(hum, flat, R"({"src":"fit","kp":4095,"kr":-1,"tl":[0,561289,4,2232865,8,0]})"); i->setText("plays", "song"); i->set("reg", -12); Out o; Song S; run(*i, o, 6, S);
      auto on = [&](size_t a, std::vector<int> pcs) { double q = 0; for (int p : pcs) q += pcShare(o.L, a, 24000, p, 400, 5000); return q; };
      const double c = on(48000, {0, 3, 7}), f = on(144000, {5, 9, 0}), after = on(240000, {5, 9, 0}); check(c > .8, "on C minor in the first bar", c); check(f > .8, "on F major after the change", f); check(after > .8, "still on F major after the last chord", after); }
    // together: every call on the beat; apart: spread out
    { auto swing = [](double tog) { auto i = make({{"song", "hum"}, {"rate", "1/4"}}, {{"tog", tog}, {"call", 40}, {"att", .001}, {"space", 0}, {"haze", 0}, {"rel", .1}}); Out o; Song S; i->noteOn(0, 60, .8); run(*i, o, 6, S); double on = 0, off = 0; for (int b = 4; b < 11; b++) { on += std::pow(10, rms(o.L, b * 24000 + 2400, b * 24000 + 7200) / 10); off += std::pow(10, rms(o.L, b * 24000 + 15600, b * 24000 + 21600) / 10); } return 10 * std::log10(on / off); }; const double a = swing(100), b = swing(0); check(a > 30 && std::fabs(b) < 6, "Together 100: on the beat, dB over the gap", a); printf("      Together 0: %.1f dB\n", b); }
    { auto i = make({{"song", "hum"}, {"rate", "1"}, {"pat", "gallop"}, {"div", "1/16"}}, {{"chop", 100}, {"call", 100}, {"att", .001}, {"space", 0}, {"haze", 0}, {"vary", 0}, {"tog", 100}, {"notel", 30}}); Out o; Song S; i->noteOn(0, 60, .8); run(*i, o, 4, S); double k = -99; double s16 = 0; for (int b = 2; b < 7; b++) { k = std::max(k, rms(o.L, b * 24000 + 600, b * 24000 + 5400)); s16 += rms(o.L, b * 24000 + 6200, b * 24000 + 7600) / 5; } check(s16 - k > 25, "Gallop leaves the kick's step free, dB", s16 - k); }
    { auto i = make({{"song", "hum"}, {"rate", "1/2"}, {"turn", "sides"}}, {{"tog", 100}, {"att", .001}, {"space", 0}, {"haze", 0}, {"width", 100}, {"many", 24}}); Out o; Song S; i->noteOn(0, 60, .8); run(*i, o, 4, S); const double a = rms(o.L, 52000, 66000) - rms(o.R, 52000, 66000), b = rms(o.L, 76000, 90000) - rms(o.R, 76000, 90000); check(a > 4 && b < -4, "Sides answer each other, dB", a - b); }
    // From the middle of the song: the same call as in passing. The singers beat against each other, so two runs that both pass this bar differ
    // by 1 to 2 dB in any 100 ms (31 Dec 2026). A fresh start may differ from a passing run no more than passing runs do among themselves.
    { auto bar3 = [](double from) { auto a = make({{"song", "pharaoh"}, {"rate", "1"}, {"plays", "song"}}, {{"att", .001}, {"space", 0}}); Song S; S.beat = from; Out o; run(*a, o, 2 + (8 - from) / 2, S); std::vector<double> v; const size_t z = (size_t)((8 - from) * 24000); for (int k = 1; k < 18; k++) v.push_back(rms(o.L, z + k * 4800, z + k * 4800 + 4800)); return v; };
      const auto ref = bar3(0); auto off = [&](double from, double& mean) { const auto v = bar3(from); double sq = 0; int n = 0; mean = 0; for (size_t k = 0; k < v.size(); k++) if (ref[k] > -45) { const double d = v[k] - ref[k]; mean += d; sq += d * d; n++; } mean /= n; return std::sqrt(sq / n); };
      double m = 0, natural = 0; for (double from : {2., 4., 5., 6.}) natural = std::max(natural, off(from, m));
      const double fresh = off(8, m); check(fresh <= natural, "begins in the middle as in passing, dB rms", fresh); printf("      passing runs among themselves: up to %.2f\n", natural); check(std::fabs(m) < 1, "and as loud on average, dB", m); }
    // what lies above half the rate folds back: a bright whistle, everything beside its own tones
    { auto n = flat; n.push_back({"many", 1}); n.push_back({"reg", 9}); n.push_back({"width", 0}); auto i = make(hum, n); Out o; Song S; i->noteOn(0, 60, .8); run(*i, o, 2, S); const double fc = hz(120 - 12 * (std::lround((108.1 + 9 - 60) / 12) == 5 ? 0 : 1)), f0 = fc / std::exp2(std::round(std::log2(fc / 230))); double on = 0, off = 0; for (double f = 60; f < 20000; f += 5.5) { const double m = tone(o.L, 24000, 24000, f), e = std::fabs(f / f0 - std::round(f / f0)) * f0; (e < 12 ? on : off) += m * m; } check(10 * std::log10(off / on) < -45, "fold-back under its own tones, dB", 10 * std::log10(off / on)); }
    for (double sr : {44100., 96000., 192000.}) { Out x, y; auto a = make(hum, flat), b = make(hum, flat, "", sr); Song S, Z; Z.sr = sr; a->noteOn(0, 60, 1); b->noteOn(0, 60, 1); run(*a, x, 2, S); run(*b, y, 2, Z); const double d = rms(x.L, 24000, 90000) - rms(y.L, (size_t)(sr / 2), (size_t)(sr * 1.875)); check(std::fabs(d) < .5, "as loud at " + std::to_string((int)sr), d); }
    // nothing jumps when dials move under a held note
    { auto i = make({{"song", "siren"}, {"rate", "4"}}, {{"res", 95}, {"att", .001}, {"many", 4}}); Out o; Song S; i->noteOn(0, 60, .8); for (int k = 0; k < 40; k++) { for (const auto& q : i->params()) if (q.key != "gain" && q.key != "seed" && q.key != "att") i->set(q.key, k & 1 ? q.max : q.min); run(*i, o, .05, S); } double pk = 0; for (float x : o.L) pk = std::isfinite(x) ? std::max(pk, (double)std::fabs(x)) : 1e9; check(pk < 4, "every dial from end to end, peak", pk); }
    printf("%d of %d passed\n", good, good + bad); return bad != 0;
}
