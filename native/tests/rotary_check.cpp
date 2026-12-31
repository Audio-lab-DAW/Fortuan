// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Chorus as a rotary speaker (dev_rotary.h, 30 Dec 2026): turns as fast as it says, takes its time to get there, bends the pitch and
// the level of the highs more than those of the lows, is about as loud as what goes in, and moves without a click.
//   build/alrotarycheck            build/alrotarycheck --wav FILE   slow, fast and slow again
#include "../engine/core/dev_modulation.h"
#include "../engine/core/json_value.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

using namespace al;
static const double SR = 48000;
static int fails = 0, total = 0;
static void check(const std::string& name, bool ok, double v) { total++; if (!ok) fails++; printf("%s %-78s %.6g\n", ok ? "ok  " : "FAIL", name.c_str(), v); }
static JValue jv(const std::string& s) { JValue v; std::string e; if (!parseJson(s, v, e)) exit(2); return v; }
typedef std::vector<float> Buf;
static std::string P(double spin, double warm = 20, double width = 80, double mix = 100) { char b[200]; snprintf(b, sizeof b, "{\"mode\":\"rotary\",\"spin\":%g,\"warm\":%g,\"width\":%g,\"mix\":%g}", spin, warm, width, mix); return b; }
static void run(const std::string& init, const Buf& in, Buf& l, Buf& r, int block = 128, std::function<void(mod::Cho&, size_t)> hook = nullptr) {
    RenderContext c; c.sampleRate = SR; c.bpm = 120; mod::Cho d(c); d.set(jv(init)); l.assign(in.size(), 0); r = l;
    for (size_t i = 0; i < in.size(); i += (size_t)block) { if (hook) hook(d, i); d.process(&in[i], &in[i], &l[i], &r[i], (int)std::min<size_t>((size_t)block, in.size() - i)); d.flushTiny(); }
}
static double rms(const Buf& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return std::sqrt(s / (double)(b - a)); }
static double db(double v) { return 20 * std::log10(std::max(1e-12, v)); }
static Buf tone(double hz, double secs, double a = .2) { Buf t((size_t)(secs * SR)); for (size_t i = 0; i < t.size(); i++) t[i] = (float)(a * std::sin(2 * M_PI * hz * (double)i / SR)); return t; }
static Buf organ(double secs) { Buf t((size_t)(secs * SR)); for (size_t i = 0; i < t.size(); i++) { const double x = 2 * M_PI * (double)i / SR; double y = 0; for (double f : {110., 164.8, 220., 277.2}) for (double k : {1., 2., 3., 4., 8.}) y += std::sin(x * f * k) / (1 + k * .4); t[i] = (float)(.045 * y); } return t; }
// the level in pieces of 10 ms, from second a on, and how often a second it goes up and down
static std::vector<double> env(const Buf& x, double a) { std::vector<double> e; const size_t n = 480; for (size_t i = (size_t)(a * SR); i + n <= x.size(); i += n) e.push_back(rms(x, i, i + n)); return e; }
static double beat(const std::vector<double>& e) { double best = 0, at = 0, m = 0; for (double v : e) m += v; m /= (double)e.size(); for (double f = .3; f < 9; f += .02) { double c = 0, s = 0; for (size_t i = 0; i < e.size(); i++) { c += (e[i] - m) * std::cos(2 * M_PI * f * (double)i * .01); s += (e[i] - m) * std::sin(2 * M_PI * f * (double)i * .01); } if (c * c + s * s > best) { best = c * c + s * s; at = f; } } return at; }
static double swing(const std::vector<double>& e) { double lo = 1e9, hi = 0; for (double v : e) { lo = std::min(lo, v); hi = std::max(hi, v); } return db(hi / lo); }
// how far the pitch goes, in cents: the time between upward crossings of zero
static double bend(const Buf& x, double hz, double a) { double last = -1, lo = 1e9, hi = 0; for (size_t i = (size_t)(a * SR); i + 1 < x.size(); i++) if (x[i] < 0 && x[i + 1] >= 0) { const double t = (double)i + x[i] / (x[i] - x[i + 1]); if (last > 0) { const double f = SR / (t - last); lo = std::min(lo, f); hi = std::max(hi, f); } last = t; } (void)hz; return 1200 * std::log2(hi / lo); }
static double jump(const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = a + 2; i < b; i++) m = std::max(m, (double)std::fabs(x[i] - 2 * x[i - 1] + x[i - 2])); return m; }

int main(int argc, char** argv) {
    Buf l, r, l2, r2; const Buf in = organ(8);
    if (argc > 2) {
        run(P(0, 30), in, l, r, 128, [](mod::Cho& d, size_t i) { if (i == 128 * 750) d.set(jv("{\"spin\":100}")); if (i == 128 * 2000) d.set(jv("{\"spin\":0}")); });
        FILE* o = fopen(argv[2], "wb"); if (!o) return 1; const uint32_t n = (uint32_t)l.size() * 4, sr = 48000, br = sr * 4, a = 36 + n, k = 16; const uint16_t one = 1, two = 2, al4 = 4, b = 16;
        fwrite("RIFF", 1, 4, o); fwrite(&a, 4, 1, o); fwrite("WAVEfmt ", 1, 8, o); fwrite(&k, 4, 1, o); fwrite(&one, 2, 1, o); fwrite(&two, 2, 1, o); fwrite(&sr, 4, 1, o); fwrite(&br, 4, 1, o); fwrite(&al4, 2, 1, o); fwrite(&b, 2, 1, o); fwrite("data", 1, 4, o); fwrite(&n, 4, 1, o);
        for (size_t i = 0; i < l.size(); i++) for (float v : {l[i], r[i]}) { const int16_t q = (int16_t)std::lround(std::max(-1.f, std::min(1.f, v)) * 32767); fwrite(&q, 2, 1, o); }
        fclose(o); return 0;
    }
    for (double sp : {0., 100.}) for (double wa : {0., 50., 100.}) { run(P(sp, wa), in, l, r); const double d = db(std::sqrt((std::pow(rms(l, 48000, l.size()), 2) + std::pow(rms(r, 48000, r.size()), 2)) / 2) / rms(in, 48000, in.size())); check("as loud as what goes in, speed " + std::to_string((int)sp) + ", drive " + std::to_string((int)wa) + ", dB off", std::fabs(d) < 1.5, d); }
    const Buf high = tone(2000, 6), low = tone(120, 6);
    run(P(0, 0), high, l, r); check("slow: the horn turns 0.8 times a second", std::fabs(beat(env(l, 1)) - .8) < .06, beat(env(l, 1)));
    run(P(100, 0), high, l, r); const double hs = swing(env(l, 1)); check("fast: the horn turns 6.7 times a second", std::fabs(beat(env(l, 1)) - 6.7) < .1, beat(env(l, 1)));
    const double hb = bend(l, 2000, 1); check("fast: the horn bends the pitch, cents", hb > 40 && hb < 160, hb);
    run(P(100, 0), low, l, r); check("fast: the drum turns 5.7 times a second", std::fabs(beat(env(l, 1)) - 5.7) < .1, beat(env(l, 1)));
    check("the lows breathe less than the highs, dB", swing(env(l, 1)) > 1 && swing(env(l, 1)) < hs * .7, swing(env(l, 1)));
    const double lb = bend(l, 120, 1); check("the lows hardly bend, cents", lb < 30, lb);
    {   // from slow to fast
        std::vector<double> v; run(P(0, 0), high, l, r, 128, [&](mod::Cho& d, size_t i) { if (i == 48000) d.set(jv("{\"spin\":100}")); v.push_back(d.turn.vh); });
        double t = 0; for (size_t i = 0; i < v.size() && !t; i++) if (v[i] > .8 + .9 * 5.9) t = (double)i * 128 / SR - 1; check("the horn takes its time to get fast, seconds", t > .5 && t < 1.2, t);
        check("no click while it speeds up", jump(l, 40000, 200000) < .035, jump(l, 40000, 200000));
    }
    run(P(100, 0, 0), high, l, r); { double d = 0; for (size_t i = 0; i < l.size(); i++) d = std::max(d, (double)std::fabs(l[i] - r[i])); check("Width 0: one microphone, both sides alike", d == 0, d); }
    run(P(60, 40, 80, 0), in, l, r); { double d = 0; for (size_t i = 0; i < l.size(); i++) d = std::max(d, (double)std::fabs(l[i] - in[i])); check("Mix 0 is the sound itself", d < 1e-7, d); }
    run(P(60, 40), in, l, r, 128); run(P(60, 40), in, l2, r2, 32); { double d = 0; for (size_t i = 0; i < l.size(); i++) d = std::max(d, (double)std::fabs(l[i] - l2[i])); check("blocks of 32 and 128 give the same", d < 1e-6, d); }
    { Buf hot = in; for (float& v : hot) v *= 20; run(P(100, 100), hot, l, r); double p = 0; bool ok = true; for (float v : l) { ok &= std::isfinite(v); p = std::max(p, (double)std::fabs(v)); } check("20 times too loud stays bounded", ok && p < 5, p); }
    { const Buf z(48000, 0.f); run(P(50, 100), z, l, r); check("silence stays silence, dB", db(rms(l, 0, l.size())) < -100, db(rms(l, 0, l.size()))); }
    printf("%d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
