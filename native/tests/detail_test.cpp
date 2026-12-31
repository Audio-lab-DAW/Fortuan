// SPDX-License-Identifier: GPL-3.0-or-later
// Detail (native/dsp/al_detail.h): bit-exact at zero, what each control does and leaves alone, edge cases, speed.
//   clang++ -std=c++17 -O3 -o detail_test native/tests/detail_test.cpp && ./detail_test [folder for before/after WAVs]
#include "../dsp/al_detail.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

using namespace al::dsp;
using Buf = std::vector<float>;
struct St { Buf l, r; double sr = 96000; };
static int fails = 0, oks = 0;
static void ok(bool c, const char* what, double a = 0, double b = 0) { (c ? oks : fails)++; printf("%s %-66s %10.3f %10.3f\n", c ? "ok  " : "FAIL", what, a, b); }

static St run(const St& x, const DetailSettings& s, DetailReport* rep = nullptr) {
    St y = x; const float* i[2] = {x.l.data(), x.r.data()}; float* o[2] = {y.l.data(), y.r.data()};
    if (!processDetail(i, o, 2, x.l.size(), x.sr, s, rep)) { printf("FAIL processDetail said no\n"); fails++; }
    return y;
}
static bool same(const Buf& a, const Buf& b) { return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size() * 4)); }
static bool clean(const Buf& a) { for (float v : a) if (!std::isfinite(v)) return false; return true; }

// power in [lo, hi) Hz, dB (Hann frames of 8192)
static double band(const Buf& x, double sr, double lo, double hi) {
    const size_t N = 8192; RealFft<double> f(N); std::vector<double> t(N); std::vector<std::complex<double>> X(N / 2 + 1); double e = 0; long m = 0;
    for (size_t p = 0; p + N <= x.size(); p += N / 2, m++) {
        for (size_t i = 0; i < N; i++) t[i] = x[p + i] * (.5 - .5 * std::cos(kTau * (double)i / N));
        f.forward(t.data(), X.data());
        for (size_t k = (size_t)std::ceil(lo * N / sr); k <= N / 2 && (double)k * sr / N < hi; k++) e += power(X[k]);
    }
    return 10 * std::log10(e / (double)std::max(1L, m) / (N * (double)N * 3 / 16) + 1e-30);
}
static Buf minus(const Buf& a, const Buf& b) { Buf d(a.size()); for (size_t i = 0; i < d.size(); i++) d[i] = a[i] - b[i]; return d; }
static double rms(const Buf& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return 10 * std::log10(s / (double)(b - a) + 1e-30); }
static double peak(const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = a; i < b; i++) m = std::max(m, (double)std::fabs(x[i])); return gainToDb(m); }

// everything above hz taken away in one transform of the whole signal (as an MP3 encoder's low pass, only steeper)
static void cut(Buf& x, double sr, double hz) {
    size_t N = 1; while (N < x.size()) N *= 2;
    RealFft<double> f(N); std::vector<double> t(N, 0.0); std::vector<std::complex<double>> X(N / 2 + 1);
    for (size_t i = 0; i < x.size(); i++) t[i] = x[i];
    f.forward(t.data(), X.data());
    for (size_t k = 0; k <= N / 2; k++) X[k] *= 1 - detail_impl::sstep(hz - 150, hz + 150, (double)k * sr / (double)N);
    f.inverse(X.data(), t.data());
    for (size_t i = 0; i < x.size(); i++) x[i] = (float)t[i];
}

// 120 bpm: kick, snare, hats, a saw chord with a slow swell, a quiet bell line far behind; all the way up to Nyquist
static St song(double sr, double sec) {
    const size_t n = (size_t)(sr * sec); St s; s.sr = sr; s.l.assign(n, 0); s.r.assign(n, 0); Noise a, b; b.seed(77);
    const double notes[4] = {130.81, 164.81, 196.0, 246.94}; double hp = 0, hq = 0;
    std::vector<double> sawL(n), sawR(n);
    for (int k = 0; k < 4; k++) for (int h = 1; h * notes[k] < std::min(sr / 2, 30000.0) && h < 180; h++) {
        const double w = kTau * notes[k] * h / sr, g = .035 / std::pow(h, 1.25), pan = .5 + .3 * std::sin(k * 2.1 + h); double cr = 1, ci = 0; const double r = std::cos(w), i = std::sin(w);
        for (size_t t = 0; t < n; t++) { sawL[t] += g * (1 - pan) * 2 * ci; sawR[t] += g * pan * 2 * ci; const double q = cr * r - ci * i; ci = cr * i + ci * r; cr = q; }
    }
    for (size_t t = 0; t < n; t++) {
        const double T = (double)t / sr, beat = std::fmod(T, .5), bar = std::fmod(T, 1.0), eighth = std::fmod(T, .25);
        const double kick = .6 * std::exp(-beat / .09) * std::sin(kTau * (48 * beat + 9 * (1 - std::exp(-beat / .03)))) * std::min(1.0, beat / .0006);
        const double sb = bar - .5, na = a.next(), nb = b.next();
        hp += .35 * (na - hp); hq += .35 * (nb - hq);
        const double sn = sb >= 0 ? .28 * std::exp(-sb / .05) * std::min(1.0, sb / .0004) : 0, hat = .1 * std::exp(-eighth / .018) * std::min(1.0, eighth / .0003);
        const double bell = .004 * std::exp(-eighth / .12) * std::sin(kTau * 2093 * T), sw = .75 + .25 * std::sin(kTau * T / 4);
        s.l[t] = (float)(kick + sn * na + hat * (na - hp) + sawL[t] * sw + bell); s.r[t] = (float)(kick + sn * nb + hat * (nb - hq) + sawR[t] * sw + bell);
    }
    return s;
}

static void wav(const std::string& f, const St& s) {
    FILE* o = fopen(f.c_str(), "wb"); if (!o) return;
    const uint32_t n = (uint32_t)s.l.size() * 8, sr = (uint32_t)s.sr, br = sr * 8, h1 = 36 + n, h2 = 16; const uint16_t a[2] = {3, 2}, b[2] = {8, 32};
    fwrite("RIFF", 1, 4, o); fwrite(&h1, 4, 1, o); fwrite("WAVEfmt ", 1, 8, o); fwrite(&h2, 4, 1, o); fwrite(a, 2, 2, o); fwrite(&sr, 4, 1, o); fwrite(&br, 4, 1, o); fwrite(b, 2, 2, o); fwrite("data", 1, 4, o); fwrite(&n, 4, 1, o);
    for (size_t i = 0; i < s.l.size(); i++) { fwrite(&s.l[i], 4, 1, o); fwrite(&s.r[i], 4, 1, o); }
    fclose(o);
}

// aldetailcheck --file <in> <out> <rate> <clarity> <sharpen> <new highs> <inner detail> <warmth> <crunch>: raw 32-bit float stereo, for tools/native-lab/nb_detail_check.py
static int file(char** a) {
    std::FILE* f = std::fopen(a[0], "rb"); if (!f) return 2;
    std::vector<float> v; float b[4096]; for (size_t n; (n = std::fread(b, 4, 4096, f)) > 0;) v.insert(v.end(), b, b + n);
    std::fclose(f); const size_t n = v.size() / 2; std::vector<float> l(n), r(n); for (size_t i = 0; i < n; i++) { l[i] = v[2 * i]; r[i] = v[2 * i + 1]; }
    DetailSettings s; s.clarity = std::atof(a[3]); s.sharpen = std::atof(a[4]); s.air = std::atof(a[5]); s.texture = std::atof(a[6]); s.warmth = std::atof(a[7]); s.crunch = std::atof(a[8]); s.matchLoudness = false;
    const float* in[2] = {l.data(), r.data()}; float* out[2] = {l.data(), r.data()}; if (!processDetail(in, out, 2, n, std::atof(a[2]), s)) return 3;
    for (size_t i = 0; i < n; i++) { v[2 * i] = l[i]; v[2 * i + 1] = r[i]; }
    f = std::fopen(a[1], "wb"); if (!f) return 2;
    const bool ok = std::fwrite(v.data(), 4, 2 * n, f) == 2 * n; return std::fclose(f) == 0 && ok ? 0 : 2;
}
int main(int argc, char** argv) {
    if (argc == 11 && !std::strcmp(argv[1], "--file")) return file(argv + 2);
    const double sr = 96000; const St full = song(sr, 8); St mp3 = full; cut(mp3.l, sr, 16000); cut(mp3.r, sr, 16000);
    const size_t n = full.l.size();
    // ---- off ----
    { St odd = full; odd.l[5] = std::numeric_limits<float>::quiet_NaN(); odd.r[9] = -0.f; const St y = run(odd, {}); ok(same(odd.l, y.l) && same(odd.r, y.r), "all at 0: out is in, bit for bit"); }
    // ---- air ----
    {
        DetailSettings s; s.air = 1; DetailReport r; const St y = run(mp3, s, &r);
        ok(r.airAdded && std::fabs(r.topHz - 16000) < 250, "finds the 16 kHz limit", r.topHz);
        ok(band(y.l, sr, 17000, 22000) > band(mp3.l, sr, 17000, 22000) + 40, "new sound at 17-22 kHz (dB after, before)", band(y.l, sr, 17000, 22000), band(mp3.l, sr, 17000, 22000));
        ok(std::fabs(band(y.l, sr, 17000, 22000) - band(full.l, sr, 17000, 22000)) < 6, "near what was cut away (dB after, original)", band(y.l, sr, 17000, 22000), band(full.l, sr, 17000, 22000));
        const Buf d = minus(y.l, mp3.l); const double left = band(d, sr, 20, 15400) - band(mp3.l, sr, 20, 15400);
        ok(left < -80, "the band below stays (change against it, dB)", left);
        ok(band(y.l, sr, 40000, 47900) < band(y.l, sr, 16500, 20000) - 15 && band(y.l, sr, 40000, 47900) > -200, "ultrasound reached and kept low (dB)", band(y.l, sr, 40000, 47900), band(y.l, sr, 16500, 20000));
        const size_t hit = (size_t)(4.75 * sr), ms = 96;       // a hat alone: the new band comes with it, not before it
        ok(rms(d, hit, hit + 10 * ms) - rms(d, hit - 10 * ms, hit) > 15, "air follows the attacks (dB 10 ms after, before)", rms(d, hit, hit + 10 * ms), rms(d, hit - 10 * ms, hit));
        DetailReport q; const St z = run(full, s, &q); ok(!q.airAdded && same(z.l, full.l), "no room above the limit: nothing added, said so", q.topHz);
        s.air = 3; const St wild = run(mp3, s); ok(band(wild.l, sr, 17000, 22000) > band(y.l, sr, 17000, 22000) + 6, "air 3 is louder than 1 (dB)", band(wild.l, sr, 17000, 22000), band(y.l, sr, 17000, 22000));
        St cd = full; cd.sr = 176400; cut(cd.l, 176400, 21000); cut(cd.r, 176400, 21000); s.air = 1; run(cd, s, &q); ok(q.airAdded && std::fabs(q.topHz - 21000) < 300, "a 44.1 kHz file at 176.4: limit found", q.topHz);
        const float* in[2] = {cd.l.data(), cd.r.data()}; ok(detectTopHz(in, 2, n, 176400) == q.topHz, "detectTopHz agrees", q.topHz);
    }
    {
        // decoded to 16 bits and then upsampled: a dither floor from the cut to 22 kHz, nothing above
        St d = mp3; Noise z; Buf f(n); for (float& v : f) v = 3e-5f * (float)z.next(); cut(f, sr, 21500); for (size_t i = 0; i < n; i++) { d.l[i] += f[i]; d.r[i] += f[i]; }
        const float* in[2] = {d.l.data(), d.r.data()}; ok(std::fabs(detectTopHz(in, 2, n, sr) - 16000) < 250, "the limit over a dither floor", detectTopHz(in, 2, n, sr));
        // a soft natural roll-off is no cliff: next to nothing is added
        St g = full; double a = 0, b = 0, c = 0; for (size_t i = 0; i < n; i++) { a += .3 * (full.l[i] - a); b += .3 * (a - b); c += .3 * (b - c); g.l[i] = g.r[i] = (float)c; }
        DetailSettings s; s.air = 1; DetailReport q; const St y = run(g, s, &q); ok(band(minus(y.l, g.l), sr, 20, 47900) < band(g.l, sr, 20, 47900) - 60, "a soft roll-off is left alone (limit, change in dB)", q.topHz, band(minus(y.l, g.l), sr, 20, 47900) - band(g.l, sr, 20, 47900));
        for (double hz : {11000., 19000.}) { St e = full; cut(e.l, sr, hz); cut(e.r, sr, hz); run(e, s, &q); ok(std::fabs(q.topHz - hz) < 300, "other limits", q.topHz, hz); }
    }
    // ---- what happens before a hit out of silence ----
    {
        St h = full; Noise z; for (size_t i = 0; i < n; i++) { const double t = std::fmod((double)i / sr, 1.0) - .5; h.l[i] = h.r[i] = t > 0 ? (float)(.5 * std::exp(-t / .06) * (z.next() + std::sin(kTau * 180 * t))) : 0.f; }
        const auto before = [&](DetailSettings s) { s.matchLoudness = false; const St y = run(h, s); const size_t p = (size_t)(3.5 * sr); return rms(y.l, p - 1920, p - 288) - rms(y.l, p, p + 960); };
        DetailSettings s; s.sharpen = 3; const double a = before(s); ok(a < -200, "sharpen 3: silence before a hit stays (dB, 3-20 ms before)", a);
        for (double v : {1., 3.}) { s = {}; s.clarity = v; double e = before(s); ok(e < (v > 1 ? -25 : -40), "clarity 1 and 3: the same", e); s = {}; s.texture = v; e = before(s); ok(e < (v > 1 ? -25 : -40), "texture 1 and 3: the same", e); s = {}; s.air = v; e = before(s); ok(e < -40, "air 1 and 3: the same", e); }
    }
    // ---- sharpen ----
    {
        DetailSettings s; s.sharpen = 1; s.matchLoudness = false; const St y = run(full, s); double up = 0, body = 0, pre = -300; int hits = 0;
        const size_t ms = 96;
        for (double t = 1.5; t < 7.5; t += 1, hits++) {        // the snares
            const size_t h = (size_t)(t * sr); up += peak(y.l, h, h + 8 * ms) - peak(full.l, h, h + 8 * ms); body += rms(y.l, h + 90 * ms, h + 200 * ms) - rms(full.l, h + 90 * ms, h + 200 * ms);
            const Buf d = minus(y.l, full.l); pre = std::max(pre, rms(d, h - 12 * ms, h - 2 * ms) - rms(full.l, h - 12 * ms, h - 2 * ms));
        }
        ok(up / hits > 1.5, "attacks up by (dB)", up / hits); ok(std::fabs(body / hits) < .7, "the body after them stays (dB)", body / hits);
        ok(pre < -30, "nothing before the attack (change against the sound there, dB)", pre);
        const auto crest = [&](const Buf& x) { return peak(x, 0, n) - rms(x, 0, n); };
        ok(crest(y.l) > crest(full.l) + .5, "crest factor up (dB after, before)", crest(y.l), crest(full.l));
        St tone = full; for (size_t i = 0; i < n; i++) tone.l[i] = tone.r[i] = (float)(.3 * std::sin(kTau * 110 * (double)i / sr) + .1 * std::sin(kTau * 3000 * (double)i / sr));
        const St z = run(tone, s); ok(rms(minus(z.l, tone.l), n / 2, n) < -100, "a steady tone is left alone (dB)", rms(minus(z.l, tone.l), n / 2, n));
    }
    // ---- clarity: tones in haze ----
    {
        St t = full; Noise z; for (size_t i = 0; i < n; i++) { double v = .01 * z.next(); for (int h = 1; h < 12; h++) v += .02 * std::sin(kTau * 523 * h * (double)i / sr); t.l[i] = t.r[i] = (float)v; }
        const auto contrast = [&](const Buf& x) { double a = 0, b = 0; for (int h = 3; h < 12; h++) { a += band(x, sr, 523 * h - 40, 523 * h + 40); b += band(x, sr, 523 * (h + .3), 523 * (h + .7)); } return (a - b) / 9; };
        DetailSettings s; double last = contrast(t.l); s.clarity = 1; DetailReport r; const St y = run(t, s, &r);
        ok(contrast(y.l) > last + 3, "clarity 1: tones over haze (dB after, before)", contrast(y.l), last); ok(std::fabs(r.lufsOut - r.lufsIn) < .2, "loudness kept (LUFS)", r.lufsOut, r.lufsIn);
        last = contrast(y.l); s.clarity = 3; ok(contrast(run(t, s).l) > last + 6, "clarity 3 goes further", contrast(run(t, s).l), last);
        s.clarity = 1; const St f = run(full, s); double tilt = 0; for (double c = 200; c < 12000; c *= 2) tilt = std::max(tilt, std::fabs(band(f.l, sr, c, c * 2) - band(full.l, sr, c, c * 2)));
        ok(tilt < 1.5, "clarity keeps the balance (largest octave change, dB)", tilt);
    }
    // ---- texture: notes that die away over a steady noise floor ----
    {
        St t = full; Noise z, z2; z2.seed(5);
        for (size_t i = 0; i < n; i++) { const double T = (double)i / sr, e = std::fmod(T, 2.0), v = .4 * std::exp(-e / .18) * std::min(1.0, e / .002) * std::sin(kTau * 1000 * T); t.l[i] = (float)(v + 2e-4 * z.next()); t.r[i] = (float)(v + 2e-4 * z2.next()); }
        DetailSettings s; s.texture = 1; s.matchLoudness = false; const St y = run(t, s);
        const auto diff = [&](double a, double b) { const size_t p = (size_t)((2 + a) * sr), q = (size_t)((2 + b) * sr); return rms(y.l, p, q) - rms(t.l, p, q); };
        ok(std::fabs(diff(0, .05)) < .7, "the loud start stays (dB)", diff(0, .05)); ok(diff(.6, .8) > 3, "the quiet tail comes up (dB)", diff(.6, .8)); ok(diff(1.8, 1.98) < 1, "the noise floor stays (dB)", diff(1.8, 1.98));
        for (size_t i = 0; i < n; i++) t.l[i] = t.r[i] = (float)(.05 * z.next()); const St h = run(t, s); ok(std::fabs(rms(h.l, 0, n) - rms(t.l, 0, n)) < .3, "plain noise stays (dB)", rms(h.l, 0, n) - rms(t.l, 0, n));
    }
    // ---- warmth ----
    {
        St t = full; for (size_t i = 0; i < n; i++) t.l[i] = t.r[i] = (float)(.25 * std::sin(kTau * 400 * (double)i / sr));
        DetailSettings s; s.warmth = 1; const St y = run(t, s); const double h1 = band(y.l, sr, 350, 450), h2 = band(y.l, sr, 750, 850), h3 = band(y.l, sr, 1150, 1250);
        ok(h2 - h1 > -32 && h2 - h1 < -22, "warmth 1: second harmonic (dB)", h2 - h1); ok(h3 < h2 - 25, "hardly any third (dB)", h3 - h1);
    }
    // ---- crunch ----
    for (double q : {48000., 96000., 192000.}) {
        St t = song(q, 2); for (size_t i = 0; i < t.l.size(); i++) t.l[i] = t.r[i] = (float)(.25 * std::sin(kTau * 4000 * (double)i / q));
        DetailSettings s; s.crunch = 1; s.matchLoudness = false; const St y = run(t, s); const double h1 = band(y.l, q, 3900, 4100), h2 = band(y.l, q, 7900, 8100), h3 = band(y.l, q, 11900, 12100);
        ok(h2 - h1 > -24 && h2 - h1 < -6, "crunch 1: the octave appears (dB under the tone)", h2 - h1, q); ok(h3 - h1 > -30, "and the twelfth (dB)", h3 - h1, q);
        const Buf d = minus(y.l, t.l); ok(band(d, q, 100, 3000) - h1 < -55, "nothing new below (dB)", band(d, q, 100, 3000) - h1, q);
        St hi = t; for (size_t i = 0; i < hi.l.size(); i++) hi.l[i] = hi.r[i] = (float)(.25 * std::sin(kTau * 11000 * (double)i / q));
        const St z = run(hi, s); if (q == 48000) ok(band(z.l, q, 14900, 15100) - band(z.l, q, 10900, 11100) < -55, "nothing folds back from 33 kHz (dB)", band(z.l, q, 14900, 15100) - band(z.l, q, 10900, 11100));
        St quiet = t; for (size_t i = 0; i < t.l.size(); i++) quiet.l[i] = quiet.r[i] = .01f * t.l[i];
        const St v = run(quiet, s); ok(std::fabs((band(v.l, q, 7900, 8100) - band(v.l, q, 3900, 4100)) - (h2 - h1)) < .5, "the same grain 40 dB quieter (dB)", band(v.l, q, 7900, 8100) - band(v.l, q, 3900, 4100), q);
    }
    // ---- all together ----
    for (int i = 0; i < kDetailPresetCount; i++) {
        DetailReport r; const St a = run(mp3, kDetailPresets[i].set, &r), b = run(mp3, kDetailPresets[i].set);
        ok(same(a.l, b.l) && same(a.r, b.r) && clean(a.l) && clean(a.r) && std::fabs(r.lufsOut - r.lufsIn) < 1.5, (std::string(kDetailPresets[i].name) + ": repeats, clean; LUFS change, true peak").c_str(), r.lufsOut - r.lufsIn, r.truePeakOutDb);
        printf("     trim %.2f dB, true peak in %.2f\n", r.trimDb, r.truePeakInDb);
        if (argc > 1) wav(std::string(argv[1]) + "/after " + kDetailPresets[i].name + ".wav", a);
    }
    if (argc > 1) { wav(std::string(argv[1]) + "/before (cut at 16k).wav", mp3); wav(std::string(argv[1]) + "/original (uncut).wav", full); }
    DetailSettings all; all.clarity = all.sharpen = all.air = all.texture = all.warmth = all.crunch = 3;
    {
        St m = mp3; m.r = m.l; const St y = run(m, all); ok(same(y.l, y.r), "the same on both sides stays the same on both sides");
        for (size_t i = 0; i < n; i++) m.r[i] = .5f * m.l[i];
        DetailSettings lin = all; const St z = run(m, lin); double e = 0; for (size_t i = 0; i < n; i++) e = std::max(e, (double)std::fabs(z.r[i] - .5f * z.l[i])); ok(e < 1e-4, "a panned sound keeps its place (largest error)", e);
        const float* in[1] = {mp3.l.data()}; Buf o = mp3.l; float* op[1] = {o.data()}; ok(processDetail(in, op, 1, n, sr, all) && clean(o), "mono");
        op[0] = m.l.data(); in[0] = m.l.data(); processDetail(in, op, 1, n, sr, all); ok(same(m.l, o), "in place gives the same");
        int calls = 0; float last = -1; bool rises = true; in[0] = mp3.l.data(); Buf u(n, 7.f); op[0] = u.data();
        processDetail(in, op, 1, n, sr, all, nullptr, [&](float p) { calls++; rises &= p >= last && p <= 1; last = p; return true; }); ok(rises && last == 1 && calls > 20, "progress rises to 1 (calls)", calls);
        std::fill(u.begin(), u.end(), 7.f); int left = calls / 2; const bool did = processDetail(in, op, 1, n, sr, all, nullptr, [&](float) { return --left > 0; }); ok(!did && u[0] == 7.f && u[n - 1] == 7.f, "stopped half way: out untouched");
    }
    // ---- a part of the sound alone, as the live preview renders it: the same as in the whole render ----
    for (double q : {44100., 88200., 96000.}) {
        St x = song(q, 9); cut(x.l, q, 16000); cut(x.r, q, 16000); const float* i[2] = {x.l.data(), x.r.data()}; DetailPlan plan;
        ok(planDetail(i, 2, x.l.size(), q, plan), "plan of a sound, rate", q);
        const char* names[] = {"window: clarity", "window: sharpen", "window: new highs", "window: inner detail", "window: warmth", "window: crunch", "window: all, pushed"};
        for (int k = 0; k < 7; k++) {
            DetailSettings s; double* v[] = {&s.clarity, &s.sharpen, &s.air, &s.texture, &s.warmth, &s.crunch}; for (int j = 0; j < 6; j++) *v[j] = k == 6 ? 3 : k == j ? 1 : 0;
            DetailReport rep; const St y = run(x, s, &rep); double worst = -300;
            for (double at : {0., 2.7183, 5.1, 7.5}) {
                const size_t a = (size_t)(at * q), n = std::min(x.l.size() - a, (size_t)(1.5 * q)); Buf l(n), r(n); float* o[2] = {l.data(), r.data()};
                if (!processDetailWindow(i, o, a, n, plan, s, rep.trimDb)) { ok(false, "window said no"); continue; }
                double e = 0, d = 0; for (size_t t = 0; t < n; t++) { e += std::pow((double)l[t] - y.l[a + t], 2) + std::pow((double)r[t] - y.r[a + t], 2); d += std::pow((double)y.l[a + t] - x.l[a + t], 2) + std::pow((double)y.r[a + t] - x.r[a + t], 2); }
                worst = std::max(worst, 10 * std::log10((e + 1e-20) / (d + 1e-20)));
            }
            ok(worst < -80 && (k != 2 || rep.airAdded), names[k], worst, q);
        }
    }
    {
        const St x = song(48000, 1); const float* i[2] = {x.l.data(), x.r.data()}; Buf l(10); float* o[2] = {l.data(), l.data()}; DetailPlan plan, none; DetailSettings s; s.clarity = 1;
        planDetail(i, 2, x.l.size(), 48000, plan);
        ok(!processDetailWindow(i, o, 0, 10, none, s) && !processDetailWindow(i, o, x.l.size() - 5, 10, plan, s) && !processDetailWindow(i, o, x.l.size() + 5, 1, plan, s), "window outside the sound, or without a plan: no");
        Buf a(4800), b(4800); float* p[2] = {a.data(), b.data()}; processDetailWindow(i, p, 1000, 4800, plan, {});
        ok(!std::memcmp(a.data(), &x.l[1000], 4800 * 4), "window with every slider at 0: bit for bit");
    }
    // ---- edges ----
    {
        const auto edge = [&](const char* what, Buf x, double rate, auto&& good) { Buf y(x.size()); const float* i[1] = {x.data()}; float* o[1] = {y.data()}; DetailReport r; const bool did = processDetail(i, o, 1, x.size(), rate, all, &r); double m = 0; for (float v : y) m = std::max(m, (double)std::fabs(v)); ok(did && clean(y) && std::isfinite(r.lufsOut) && std::isfinite(r.truePeakOutDb) && good(y), what, m, r.lufsOut); };
        const auto any = [](const Buf&) { return true; };
        edge("no samples", {}, 48000, any); edge("one sample", {.5f}, 48000, any); edge("100 samples", Buf(100, .25f), 192000, any);
        edge("silence stays silence", Buf(50000, 0.f), 44100, [](const Buf& y) { for (float v : y) if (v != 0) return false; return true; });
        edge("DC stays DC", Buf(50000, .5f), 44100, [](const Buf& y) { for (float v : y) if (std::fabs(v - .5f) > 1e-5) return false; return true; });
        Buf sq(96000); for (size_t i = 0; i < sq.size(); i++) sq[i] = (i / 48) & 1 ? 1.f : -1.f; edge("clipped square wave", sq, 96000, any);
        Buf bad(48000, .1f); bad[100] = std::numeric_limits<float>::quiet_NaN(); bad[200] = std::numeric_limits<float>::infinity(); bad[300] = 1e30f; edge("broken samples", bad, 48000, any);
        Buf tiny(48000, 1e-40f); edge("denormals", tiny, 48000, any);
        Buf click(48000, 0.f); click[24000] = 1; edge("one click", click, 384000, any);
        Buf low(96000); for (size_t i = 0; i < low.size(); i++) low[i] = (float)(.3 * std::sin(kTau * 440 * (double)i / 48000)); edge("a lone low tone", low, 48000, any);
        for (double q : {44100., 48000., 88200., 176400., 192000., 352800., 384000.}) { const St s = song(q, 1); const St y = run(s, all); ok(clean(y.l) && y.l.size() == s.l.size(), "rate", q); }
        DetailSettings w; w.clarity = std::numeric_limits<double>::quiet_NaN(); w.air = -4; ok(same(run(mp3, w).l, mp3.l), "settings out of range count as off");
    }
    // ---- speed ----
    {
        St m; m.sr = sr; for (int i = 0; i < 8; i++) { m.l.insert(m.l.end(), mp3.l.begin(), mp3.l.end()); m.r.insert(m.r.end(), mp3.r.begin(), mp3.r.end()); } m.l.resize((size_t)(60 * sr)); m.r.resize(m.l.size());
        const auto time = [&](const char* what, const DetailSettings& s) { const auto t = std::chrono::steady_clock::now(); run(m, s); printf("     %-10s %.2f s for a minute of stereo at 96 kHz\n", what, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count()); };
        DetailSettings s; s.clarity = 1; time("clarity", s); s = {}; s.sharpen = 1; time("sharpen", s); s = {}; s.air = 1; time("air", s); s = {}; s.texture = 1; time("texture", s); s = {}; s.warmth = 1; time("warmth", s); s = {}; s.crunch = 1; time("crunch", s); time("all", all);
    }
    printf("%d ok, %d failed\n", oks, fails);
    return fails ? 1 : 0;
}
