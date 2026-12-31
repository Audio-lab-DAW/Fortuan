// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Keys (keybd.cpp): pitch, level, touch, letting go, rest, block sizes, cost.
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
static std::unique_ptr<Instrument> make(const Txt& t, const Num& n, double sr = SR) { auto i = makeInstrument("keybd"); for (auto& q : t) i->setText(q.first, q.second); for (auto& q : n) i->set(q.first, q.second); i->prepare(sr); return i; }
static void run(Instrument& i, Out& o, double sec, int block = 128, double sr = SR) { long n = (long)(sec * sr); while (n > 0) { const int m = (int)std::min<long>(n, block); const size_t at = o.L.size(); o.L.resize(at + m); o.R.resize(at + m); i.process(&o.L[at], &o.R[at], m); n -= m; } }
static double tone(const std::vector<float>& x, size_t a, size_t n, double f, double sr = SR) { std::complex<double> s = 0; double w = 0; for (size_t i = 0; i < n; i++) { const double h = .5 - .5 * std::cos(6.283185307 * i / n); s += h * x[a + i] * std::polar(1., -6.283185307 * f * i / sr); w += h; } return 2 * std::abs(s) / w; }
static double rms(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return 10 * std::log10(s / (double)(b - a) + 1e-20); }
static double peakHz(const std::vector<float>& x, size_t a, size_t n, double f) { double best = 0, at = 0; for (double c = -60; c <= 60; c += .5) { const double q = f * std::exp2(c / 1200), m = tone(x, a, n, q); if (m > best) best = m, at = c; } return at; }
int main() {
    const Txt none{{"spin", "off"}};
    const std::vector<std::pair<std::string, Txt>> K = {{"organ", {{"kind", "organ"}}}, {"tine", {{"kind", "epiano"}}}, {"reed", {{"kind", "epiano"}, {"ep", "reed"}}}, {"clav", {{"kind", "clav"}}},
        {"strings", {{"kind", "tape"}}}, {"choir", {{"kind", "tape"}, {"reel", "choir"}}}, {"flute", {{"kind", "tape"}, {"reel", "flute"}}}};
    for (auto& q : K) {
        const Num flat{{"d1", 0}, {"d2", 0}, {"d4", 0}, {"age", 0}, {"width", 0}};
        for (int note : {36, 60, 84}) { auto i = make(q.second, flat); Out o; i->noteOn(0, note, .8); run(*i, o, 1.6); const double f = 440 * std::exp2((note - 69) / 12.), c = peakHz(o.L, 24000, 40000, f); check(std::fabs(c) < (q.first == "strings" ? 9 : 7), q.first + " in tune at " + std::to_string(note), c); }
        auto i = make(q.second, {}); Out o; for (int n : {48, 55, 60, 64}) i->noteOn(0, n, .8); run(*i, o, 1); const double lv = rms(o.L, 0, 48000); double pk = 0; for (float x : o.L) pk = std::max(pk, (double)std::fabs(x));
        check(lv > -26 && lv < -11 && pk < 1, q.first + " a chord's loudness, dB", lv); printf("      peak %.2f\n", pk);
        i->allNotesOff(); run(*i, o, 6); double end = 0; for (size_t k = o.L.size() - 48000; k < o.L.size(); k++) end = std::max(end, (double)std::fabs(o.L[k])); check(end == 0, q.first + " falls silent", end);
        // the same whatever the block, and again after a rest
        for (int b : {17, 512}) { auto a = make(q.second, {{"sway", 40}, {"drive", 40}}), c = make(q.second, {{"sway", 40}, {"drive", 40}}); a->setText("spin", "slow"); c->setText("spin", "slow"); Out x, y; for (auto* p : {&a, &c}) { (*p)->noteOn(0, 50, .9); (*p)->noteOn(0, 57, .5); } run(*a, x, .5, 128); run(*c, y, .5, b); double d = 0; for (size_t k = 0; k < x.L.size(); k++) d = std::max(d, (double)std::fabs(x.L[k] - y.L[k])); check(d < 1e-6, q.first + " the same in blocks of " + std::to_string(b), d); }
        if (q.first != "organ") { auto a = make(q.second, {}), c = make(q.second, {}); Out x, y; a->noteOn(0, 60, 1); c->noteOn(0, 60, .3); run(*a, x, .6); run(*c, y, .6); check(rms(x.L, 0, 28800) - rms(y.L, 0, 28800) > 6, q.first + " hears your touch, dB", rms(x.L, 0, 28800) - rms(y.L, 0, 28800)); }
        // mirror tones: a high note, everything between its overtones
        { auto a = make(q.second, {{"drive", 60}, {"bark", 80}, {"tone", 100}, {"age", 0}, {"vdep", 0}}); Out x; a->noteOn(0, 93, 1); run(*a, x, 1); const double f0 = 1760; double tot = 0, off = 0; for (double f = 100; f < 20000; f += 11) { const double m = tone(x.L, 24000, 8192, f), e = std::fabs(f / f0 - std::round(f / f0)) * f0; tot += m * m; if (e > 90) off += m * m; } if (q.first != "organ" && q.first != "clav") check(10 * std::log10(off / tot) < (q.first == "flute" ? -20 : -34), q.first + " clean at A6, dB", 10 * std::log10(off / tot)); }
        // cost with eight keys
        { auto a = make(q.second, {}); a->setText("spin", "slow"); for (int n : {36, 48, 52, 55, 60, 64, 67, 72}) a->noteOn(0, n, .8); Out x; x.L.reserve(500000); const auto t = std::chrono::steady_clock::now(); run(*a, x, 4); const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 4 * 100; check(s < 4, q.first + " percent of a core, eight keys", s); }
    }
    // the drawbars
    for (int d = 0; d < 9; d++) { const int foot[9] = {-12, 7, 0, 12, 19, 24, 28, 31, 36}; Num n; for (int k = 0; k < 9; k++) n.push_back({"d" + std::to_string(k + 1), k == d ? 8. : 0.}); n.push_back({"drive", 0}); n.push_back({"tone", 100}); auto i = make({{"kind", "organ"}}, n); Out o; i->noteOn(0, 48, .8); run(*i, o, 1); const double f = 440 * std::exp2((48 + foot[d] - 69) / 12.), m = tone(o.L, 16000, 24000, f); check(m > .05, "drawbar " + std::to_string(d + 1) + " sounds where it should", m); }
    { auto i = make({{"kind", "organ"}}, {{"perc", 100}, {"click", 0}, {"drive", 0}, {"d1", 0}, {"d2", 0}, {"d4", 0}}); Out o; i->noteOn(0, 60, .8); run(*i, o, .4); const size_t a = o.L.size(); i->noteOn(0, 64, .8); run(*i, o, .3); const double one = tone(o.L, 0, 4800, 523.25), two = tone(o.L, a, 4800, 659.26); check(one > 6 * two, "percussion only on the first key", one / (two + 1e-9)); }
    { auto jump = [](double c) { auto i = make({{"kind", "organ"}}, {{"click", c}, {"tone", 100}}); Out o; i->noteOn(0, 48, .8); run(*i, o, .05); double h = 0; for (size_t k = 2; k < 960; k++) h += std::pow(o.L[k] - 2 * o.L[k - 1] + o.L[k - 2], 2); return 10 * std::log10(h); }; check(jump(100) - jump(0) > 6, "Click clicks, dB more", jump(100) - jump(0)); }
    { auto bark = [](double v) { auto i = make({{"kind", "epiano"}}, {{"bark", 80}, {"bell", 0}, {"drive", 0}, {"tone", 100}}); Out o; i->noteOn(0, 48, v); run(*i, o, .5); return 20 * std::log10(tone(o.L, 2000, 16000, 261.63) / tone(o.L, 2000, 16000, 130.81)); }; check(bark(1) - bark(.3) > 4, "harder barks more, dB", bark(1) - bark(.3)); }
    { auto i = make({{"kind", "clav"}}, {{"mute", 100}}), j = make({{"kind", "clav"}}, {}); Out a, b; i->noteOn(0, 48, .8); j->noteOn(0, 48, .8); run(*i, a, .5); run(*j, b, .5); check(rms(b.L, 14400, 24000) - rms(a.L, 14400, 24000) > 20, "Mute shortens the string, dB", rms(b.L, 14400, 24000) - rms(a.L, 14400, 24000)); }
    { auto i = make({{"kind", "tape"}, {"ends", "true"}}, {}); Out o; i->noteOn(0, 60, .8); run(*i, o, 9); check(rms(o.L, 7 * 48000, 8 * 48000 - 4800) > -40 && rms(o.L, 420000, 432000) < -80, "the tape runs out after 8 s", rms(o.L, 420000, 432000)); }
    { auto wob = [](const char* s) { auto i = make({{"kind", "organ"}, {"spin", s}}, {{"turn", 100}}); Out o; i->noteOn(0, 72, .8); run(*i, o, 2); double lo = 0, hi = -99; for (int k = 20; k < 95; k++) { const double r = rms(o.L, k * 960, (k + 1) * 960); lo = std::min(lo, r); hi = std::max(hi, r); } return hi - lo; }; check(wob("fast") > 3 && wob("off") < 1, "the speaker turns, dB", wob("fast")); }
    for (double sr : {44100., 96000., 192000.}) for (auto& q : K) { auto i = make(q.second, {}, sr); i->setText("spin", "fast"); Out o; for (int n = 24; n < 108; n += 4) i->noteOn(0, n, 1); run(*i, o, .3, 256, sr); double pk = 0; for (float x : o.L) pk = std::isfinite(x) ? std::max(pk, (double)std::fabs(x)) : 1e9; check(pk < 3, q.first + " 21 keys at " + std::to_string((int)sr), pk); }
    printf("%d of %d passed\n", good, good + bad); return bad != 0;
}
