// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Drive as an amplifier (dev_amp.h, 30 Dec 2026): five amps and four cabinets. Plucked strings go in; what comes out is finite, about as
// loud as what went in at every Drive, with more overtones the higher it stands; the three tone dials and the microphone do what they say;
// a sound equal on both sides is worked out once and stays equal; turned dials and changed amps make no click; what folds back stays low.
//   build/alampcheck            the checks
//   build/alampcheck --level    the table for amp_voices.h: how many dB each amp needs to be as loud as what goes in
//   build/alampcheck --wav DIR  what they sound like
#include "../engine/core/dev_amp.h"
#include "../engine/core/json_value.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

using namespace al;
static const double SR = 48000;
static int fails = 0, total = 0;
static void check(const std::string& name, bool ok, double v) { total++; if (!ok) fails++; printf("%s %-78s %.6g\n", ok ? "ok  " : "FAIL", name.c_str(), v); }
static JValue jv(const std::string& s) { JValue v; std::string e; if (!parseJson(s, v, e)) { fprintf(stderr, "bad json %s\n", s.c_str()); exit(2); } return v; }
typedef std::vector<float> Buf;
static void run(const std::string& init, const Buf& l, const Buf& r, Buf& oL, Buf& oR, int block = 128, std::function<void(amp::Drive&, size_t)> hook = nullptr, double sr = SR) {
    RenderContext c; c.sampleRate = sr; c.bpm = 120; amp::Drive d(c); d.init(jv(init)); d.ready();   /* as a loaded song makes it */  oL.assign(l.size(), 0); oR.assign(l.size(), 0);
    for (size_t i = 0; i < l.size(); i += (size_t)block) { if (hook) hook(d, i); c.currentFrame = (double)i; d.process(&l[i], &r[i], &oL[i], &oR[i], (int)std::min<size_t>((size_t)block, l.size() - i)); d.flushTiny(); }
}
static std::string P(const char* a, double drive, const std::string& more = "") { return "{\"amp\":\"" + std::string(a) + "\",\"drive\":" + std::to_string(drive) + ",\"low\":50,\"mid\":50,\"high\":50,\"mic\":45,\"cab\":\"own\",\"mix\":100,\"out\":-7.4" + (more.empty() ? "" : "," + more) + "}"; }
// plucked strings: a chord for a guitar, single notes for a bass
static Buf strings(bool bass, double secs, double level) {
    Buf o((size_t)(secs * SR)); uint32_t s = 7;
    const std::vector<std::vector<double>> G = {{82.4, 123.5, 164.8, 207.7}, {110, 164.8, 220, 261.6}, {329.6}, {392}, {98, 146.8, 196, 246.9}}, B = {{41.2}, {55}, {61.7}, {82.4}, {49}};
    const auto& T = bass ? B : G; const size_t step = (size_t)(.6 * SR);
    for (size_t at = 0, k = 0; at < o.size(); at += step, k++)
        for (double f : T[k % T.size()]) {
            const size_t n = (size_t)(SR / f); std::vector<double> d(n); double w = 0;
            for (auto& v : d) { s = s * 1664525u + 1013904223u; const double x = (double)(s >> 8) / 8388608. - 1; w += .35 * (x - w); v = w; }
            for (size_t i = 0; i < step && at + i < o.size(); i++) { const size_t q = i % n; const double y = d[q]; d[q] = .4985 * (y + d[(q + 1) % n]); o[at + i] += (float)(y * std::min(1., (double)(step - i) / 480)); }
        }
    double p = 0; for (float v : o) p = std::max(p, (double)std::fabs(v)); for (float& v : o) v = (float)(v / p * level);
    return o;
}
static Buf sine(double hz, double secs, double a, double sr = SR) { Buf t((size_t)(secs * sr)); for (size_t i = 0; i < t.size(); i++) t[i] = (float)(a * std::sin(2 * M_PI * hz * (double)i / sr)); return t; }
static double db(double v) { return 20 * std::log10(std::max(v, 1e-12)); }
static double rms(const Buf& x, size_t a = 0) { double s = 0; for (size_t i = a; i < x.size(); i++) s += (double)x[i] * x[i]; return std::sqrt(s / (double)std::max<size_t>(1, x.size() - a)); }
static double loud(const Buf& x) {   // as an ear weighs it: the two filters of BS.1770, near enough
    sat::Bq a, b; const amp::Coef h = amp::filter(amp::HighShelf, 1500, .7, 4, SR), l = amp::filter(amp::HighPass, 38, .5, 0, SR); double s = 0;
    for (float v : x) { const double y = b.run(l.c, a.run(h.c, v)); s += y * y; }
    return 10 * std::log10(s / (double)x.size() + 1e-15);
}
static double harm(const Buf& x, double hz, size_t a, double sr = SR) { const double w = 2 * M_PI * hz / sr, cw = 2 * std::cos(w); double s1 = 0, s2 = 0; for (size_t i = a; i < x.size(); i++) { const double s = x[i] + cw * s1 - s2; s2 = s1; s1 = s; } return std::sqrt(std::max(0., s1 * s1 + s2 * s2 - cw * s1 * s2)) / ((double)(x.size() - a) / 2); }
static bool finite(const Buf& x) { for (float v : x) if (!std::isfinite(v)) return false; return true; }
static double step(const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = a + 2; i < b; i++) m = std::max(m, (double)std::fabs(x[i] - 2 * x[i - 1] + x[i - 2])); return m; }
static void wav(const std::string& f, const Buf& x) {
    FILE* o = fopen(f.c_str(), "wb"); if (!o) return; const uint32_t n = (uint32_t)x.size() * 2, sr = (uint32_t)SR, br = sr * 2, a = 36 + n, k = 16; const uint16_t one = 1, two = 2, b = 16;
    fwrite("RIFF", 1, 4, o); fwrite(&a, 4, 1, o); fwrite("WAVEfmt ", 1, 8, o); fwrite(&k, 4, 1, o); fwrite(&one, 2, 1, o); fwrite(&one, 2, 1, o); fwrite(&sr, 4, 1, o); fwrite(&br, 4, 1, o); fwrite(&two, 2, 1, o); fwrite(&b, 2, 1, o); fwrite("data", 1, 4, o); fwrite(&n, 4, 1, o);
    for (float v : x) { const int16_t q = (int16_t)std::lround(std::max(-1.f, std::min(1.f, v)) * 32767); fwrite(&q, 2, 1, o); }
    fclose(o);
}

int main(int argc, char** argv) {
    const Buf gtr = strings(false, 6, .5), bas = strings(true, 6, .5); Buf l, r, l2, r2;
    const size_t a0 = 4800;
    if (argc > 1 && !strcmp(argv[1], "--level")) {
        for (int a = 0; a < amp::kAmps; a++) {
            const auto& v = amp::voice(a); const Buf& in = a == 4 ? bas : gtr; printf("%-6s {", v.id);
            for (int k = 0; k < 5; k++) { run(P(v.id, k * 25), in, in, l, r); printf("%s%.1f", k ? ", " : "", v.level[k] + loud(in) - loud(l)); }
            printf("}\n");
        }
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "--wav")) {
        for (int a = 0; a < amp::kAmps; a++) for (int d : {20, 60, 95}) { const Buf& in = a == 4 ? bas : gtr; run(P(amp::voice(a).id, d), in, in, l, r); wav(std::string(argv[2]) + "/" + amp::voice(a).id + std::to_string(d) + ".wav", l); }
        wav(std::string(argv[2]) + "/dry-guitar.wav", gtr); wav(std::string(argv[2]) + "/dry-bass.wav", bas);
        return 0;
    }
    for (int a = 0; a < amp::kAmps; a++) {
        const std::string id = amp::voice(a).id; const Buf& in = a == 4 ? bas : gtr;
        double off = 0, was = -99; bool ok = true, grows = true;
        for (int d = 0; d <= 100; d += 10) {
            run(P(id.c_str(), d), in, in, l, r); ok &= finite(l); off = std::max(off, std::fabs(loud(l) - loud(in)));
            const Buf t = sine(220, 1, .25); run(P(id.c_str(), d, "\"cab\":\"off\""), t, t, l, r); double h = 0; for (int k = 2; k < 12; k++) h += std::pow(harm(l, 220 * k, a0), 2);
            const double now = db(std::sqrt(h) / harm(l, 220, a0)); grows &= now > was - 1; was = now;
        }
        check(id + ": as loud as what goes in at every Drive, dB off", ok && off < 1.5, off);
        check(id + ": Drive brings overtones, dB at the end", grows && was > -20, was);
        // the dials
        auto at = [&](const std::string& more, double hz) { const Buf t = sine(hz, .6, .002); run(P(id.c_str(), 0, more), t, t, l, r); return db(rms(l, a0) / rms(t, a0)); };
        const auto& v = amp::voice(a);
        check(id + ": Low moves the lows, dB", at("\"low\":100", 60) - at("\"low\":0", 60) > 15, at("\"low\":100", 60) - at("\"low\":0", 60));
        check(id + ": Middle moves the middle, dB", at("\"mid\":100", v.mf) - at("\"mid\":0", v.mf) > 15, at("\"mid\":100", v.mf) - at("\"mid\":0", v.mf));
        check(id + ": High moves the highs, dB", at("\"high\":100", 5000) - at("\"high\":0", 5000) > 15, at("\"high\":100", 5000) - at("\"high\":0", 5000));
        check(id + ": the microphone at the edge is darker, dB at 4 kHz", at("\"mic\":0", 4000) - at("\"mic\":100", 4000) > 6, at("\"mic\":0", 4000) - at("\"mic\":100", 4000));
        check(id + ": the cabinet takes the fizz away, dB at 10 kHz", at("", 10000) - at("\"cab\":\"off\"", 10000) < -12, at("", 10000) - at("\"cab\":\"off\"", 10000));
        // what folds back: a high tone, pushed hard, no cabinet
        const double f = 5203; const Buf t = sine(f, 1, .25); run(P(id.c_str(), 100, "\"cab\":\"off\""), t, t, l, r); double worst = 0;
        for (int k = 5; k < 30; k++) { double q = std::fmod(f * k, SR); if (q > SR / 2) q = SR - q; if (q < 150 || std::fabs(std::remainder(q, f)) < 60) continue; worst = std::max(worst, harm(l, q, a0)); }
        check(id + ": what folds back at full Drive lies under the tone, dB", db(worst / harm(l, f, a0)) < -35, db(worst / harm(l, f, a0)));
        // rest: nothing in, nothing out
        const Buf none(24000, 0.f); run(P(id.c_str(), 100), none, none, l, r); check(id + ": silence stays silence, dB", db(rms(l)) < -140, db(rms(l)));
    }
    run(P("rock", 60), gtr, gtr, l, r); check("both sides alike stay alike", !memcmp(l.data(), r.data(), l.size() * 4), 0);
    { Buf other = gtr; for (size_t i = 100000; i < other.size(); i++) other[i] *= .5f; run(P("rock", 60), gtr, other, l2, r2); double d = 0; for (size_t i = 0; i < l.size(); i++) d = std::max(d, (double)std::fabs(l[i] - l2[i])); check("the left side is the same whatever the right one does (sag aside)", d < .2, d); bool apart = false; for (size_t i = 100000; i < l.size(); i++) apart |= l2[i] != r2[i]; check("two sides that part are played apart", apart, 0); }
    run(P("lead", 70), gtr, gtr, l, r, 128); run(P("lead", 70), gtr, gtr, l2, r2, 32); { double d = 0; for (size_t i = 0; i < l.size(); i++) d = std::max(d, (double)std::fabs(l[i] - l2[i])); check("blocks of 32 and 128 give the same", d < 1e-6, d); }
    run(P("lead", 70, "\"mix\":0"), gtr, gtr, l, r); check("Mix 0 is as loud as the sound itself, dB off", std::fabs(db(rms(l) / rms(gtr)) + 7.4) < .05, db(rms(l) / rms(gtr)) + 7.4);
    {   // moved by hand
        const Buf t = sine(110, 3, .2); const size_t half = 72000; const std::string base = P("clean", 20); run(base, t, t, l, r); const double calm0 = step(l, half, half + 9600);
        for (auto& m : std::vector<std::pair<std::string, std::string>>{{"Low", "{\"low\":90}"}, {"High", "{\"high\":10}"}, {"microphone", "{\"mic\":100}"}, {"Drive", "{\"drive\":35}"}, {"another amp", "{\"amp\":\"blues\"}"}, {"another cabinet", "{\"cab\":\"four\"}"}, {"amp off", "{\"amp\":\"off\"}"}}) {
            // what it is moved to may have sharper bends of its own: that is no click
            run(base.substr(0, base.size() - 1) + "," + m.second.substr(1), t, t, l, r); const double calm = std::max(calm0, step(l, half, half + 9600));
            run(base, t, t, l, r, 128, [&](amp::Drive& d, size_t i) { if (i == half - half % 128) d.set(jv(m.second)); });
            const double now = step(l, half - 200, half + 9600); check("no click when moved: " + m.first, finite(l) && now < calm * 6 + 2e-3, now / calm);
        }
    }
    { Buf hot = gtr; for (float& v : hot) v *= 16; run(P("lead", 100), hot, hot, l, r); double p = 0; for (float v : l) p = std::max(p, (double)std::fabs(v)); check("16 times too loud stays bounded", finite(l) && p < 4, p); }
    for (double sr : {44100., 96000., 192000.}) { const Buf t = sine(330, 1, .2, sr); run(P("rock", 80), t, t, l, r, 128, nullptr, sr); check("runs at " + std::to_string((int)sr), finite(l) && rms(l) > .01, rms(l)); }
    { const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 5; i++) run(P("lead", 70), gtr, gtr, l, r); const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); printf("     one lead amp, alike on both sides: %.2f %% of a core\n", s / 30 * 100); }
    {   // a dial as the parameter table brings it: one number at its place
        const std::string b = P("blues", 20); Buf l3, r3; run(b.substr(0, b.size() - 1) + ",\"low\":100,\"drive\":80}", gtr, gtr, l, r);
        run(b.substr(0, b.size() - 1) + ",\"low\":50}", gtr, gtr, l3, r3, 128, [&](amp::Drive& d, size_t i) { if (!i) { d.setNum(d.numIdx("low"), 100); d.setNum(d.numIdx("drive"), 80); } });
        const size_t h = l.size() / 2; double e = 0; for (size_t i = h; i < l.size(); i++) e = std::max(e, (double)std::fabs(l[i] - l3[i])); check("a dial turned while it plays reaches the amp", e < 2e-3, e);
    }
    printf("%d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
