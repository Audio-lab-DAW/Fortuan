// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Saturate's ways and its tuned feedback (dev_satroute.h): `bands` without feedback is dev_sat.h bit for bit; each way sounds, stays
// bounded and gives the same at every block size; the feedback rings on its note and goes silent after the sound; nothing clicks.
//   build/alsatroutecheck [--wav DIR]
#include "../engine/core/dev_satroute.h"
#include "../engine/core/json_value.h"
#include <chrono>
#include <cstdio>
#include <functional>
using namespace al;
using Buf = std::vector<float>;
static const double SR = 48000;
static int fails = 0, total = 0;
static void check(const std::string& name, bool ok, double v) { total++; if (!ok) fails++; printf("%s %-78s %.6g\n", ok ? "ok  " : "FAIL", name.c_str(), v); }
static JValue jv(const std::string& s) { JValue v; std::string e; if (!parseJson(s, v, e)) { printf("bad json %s\n", s.c_str()); exit(2); } return v; }
template <class D> static void run(const std::string& js, const Buf& L, const Buf& R, Buf& a, Buf& b, int block = 128, const std::function<void(D&, size_t)>& hook = {}, double sr = SR) {
    RenderContext c; c.sampleRate = sr; D d(c); d.init(jv(js)); d.ready();   /* as a loaded song makes it */  a.assign(L.size(), 0); b.assign(L.size(), 0); int w = 0;
    for (size_t i = 0; i < L.size(); i += (size_t)block) { if (hook) hook(d, i); const int m = (int)std::min<size_t>((size_t)block, L.size() - i); d.process(&L[i], &R[i], &a[i], &b[i], m); if ((++w & 15) == 0) d.flushTiny(); }
}
static double rms(const Buf& x, size_t a = 0, size_t b = 0) { if (!b) b = x.size(); double s = 0; for (size_t i = a; i < b; i++) s += (double)x[i] * x[i]; return std::sqrt(s / (double)std::max<size_t>(1, b - a)); }
static double db(double v) { return 20 * std::log10(std::max(v, 1e-12)); }
static double peak(const Buf& x) { double p = 0; for (float v : x) p = std::max(p, (double)std::fabs(v)); return p; }
static double apart(const Buf& a, const Buf& b, size_t from = 0) { double d = 0; for (size_t i = from; i < a.size(); i++) d = std::max(d, (double)std::fabs(a[i] - b[i])); return d; }
static bool finite(const Buf& x) { for (float v : x) if (!std::isfinite(v)) return false; return true; }
static double harm(const Buf& x, double hz, size_t a, size_t b) { double re = 0, im = 0, c = 1, d = 0, p = 1, q = 0; const double w = 2 * M_PI * hz / SR, cw = std::cos(w), sw = std::sin(w), u = 2 * M_PI / (double)(b - a), cu = std::cos(u), su = std::sin(u); for (size_t i = a; i < b; i++) { const double v = x[i] * (.5 - .5 * p); re += v * c; im += v * d; double t = c * cw - d * sw; d = c * sw + d * cw; c = t; t = p * cu - q * su; q = p * su + q * cu; p = t; } return std::hypot(re, im) / (double)(b - a) * 4; }
static double step(const Buf& x, size_t a, size_t b) { double m = 0; for (size_t i = a; i < b; i++) m = std::max(m, (double)std::fabs(x[i] - 3 * x[i - 1] + 3 * x[i - 2] - x[i - 3])); return m; }
static std::string P(const std::string& o) { return "{\"m1\":\"tube\",\"m2\":\"tube\",\"m3\":\"tube\",\"x1\":150,\"x2\":2500,\"d1\":20,\"d2\":20,\"d3\":20,\"l1\":0,\"l2\":0,\"l3\":0,\"bias\":0,\"tone\":20000,\"mix\":100,\"out\":0,\"fb\":0,\"fbn\":45,\"route\":\"bands\"" + (o.empty() ? "" : "," + o) + "}"; }
static Buf noise(double secs, double amp, uint32_t s = 7) { Buf t((size_t)(secs * SR)); for (float& v : t) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; v = (float)(amp * ((double)s / 2147483648.0 - 1)); } return t; }
static void wav(const std::string& f, const Buf& l, const Buf& r) { FILE* o = fopen(f.c_str(), "wb"); if (!o) return; const uint32_t n = (uint32_t)l.size() * 4, sr = 48000, bps = sr * 4, len = 36 + n, sixteen = 16; const uint16_t h[4] = {1, 2, 4, 16}; fwrite("RIFF", 1, 4, o); fwrite(&len, 4, 1, o); fwrite("WAVEfmt ", 1, 8, o); fwrite(&sixteen, 4, 1, o); fwrite(h, 2, 2, o); fwrite(&sr, 4, 1, o); fwrite(&bps, 4, 1, o); fwrite(h + 2, 2, 2, o); fwrite("data", 1, 4, o); fwrite(&n, 4, 1, o); for (size_t i = 0; i < l.size(); i++) for (float v : {l[i], r[i]}) { const int16_t q = (int16_t)std::lround(std::max(-1.f, std::min(1.f, v)) * 32767); fwrite(&q, 2, 1, o); } fclose(o); }
int main(int argc, char** argv) {
    Buf bass((size_t)(3 * SR)), other; for (size_t i = 0; i < bass.size(); i++) { const double t = (double)i / SR, e = t < 2 ? std::exp(-1.5 * std::fmod(t, .5)) * std::min(1., std::fmod(t, .5) * 200) : 0; double s = 0; for (int k = 1; k < 20; k++) s += std::sin(2 * M_PI * 55 * k * t) / k; bass[i] = (float)(.25 * e * s); }
    other = bass; for (size_t i = 0; i < other.size(); i++) other[i] = (float)(other[i] * .7 + .05 * std::sin(2 * M_PI * 660 * (double)i / SR) * (i < 96000));
    Buf a, b, c, d;
    run<sat::Saturate>(P(""), bass, other, a, b); run<sat::Ways>(P(""), bass, other, c, d); check("bands without feedback: the same bits as before", a == c && b == d, apart(a, c));
    const double was = db(rms(a, 0, 96000));
    for (std::string w : {"row", "side", "ms"}) {
        const std::string r = "\"route\":\"" + w + "\"";
        run<sat::Ways>(P(r), bass, other, a, b); check(w + ": sounds, dB beside bands", finite(a) && finite(b) && std::fabs(db(rms(a, 0, 96000)) - was) < 9, db(rms(a, 0, 96000)) - was);
        run<sat::Ways>(P(r), bass, other, c, d, 37); check(w + ": the same at blocks of 37", apart(a, c) < 2e-5 && apart(b, d) < 2e-5, apart(a, c));
        run<sat::Ways>(P(r + ",\"mix\":0"), bass, other, a, b); check(w + ": Mix 0 is as loud as the sound itself, dB", std::fabs(db(rms(a) / rms(bass))) < .1 && std::fabs(db(rms(b) / rms(other))) < .1, db(rms(a) / rms(bass)));
        const Buf t = noise(1, .001); run<sat::Ways>(P(r + ",\"d1\":0,\"d2\":0,\"d3\":0,\"m1\":\"soft\",\"m2\":\"soft\",\"m3\":\"soft\""), t, t, a, b); run<sat::Ways>(P(r + ",\"d1\":0,\"d2\":0,\"d3\":0,\"m1\":\"soft\",\"m2\":\"soft\",\"m3\":\"soft\",\"mix\":50"), t, t, c, d);
        check(w + ": half mixed stays in step with the dry sound, dB", std::fabs(db(rms(c, 9600) / (.5 * (rms(a, 9600) + rms(t, 9600))))) < .2, db(rms(c, 9600) / (.5 * (rms(a, 9600) + rms(t, 9600)))));
        run<sat::Ways>(P(r), bass, bass, a, b, 128, [](sat::Ways& q, size_t i) { if (!i) q.setNum(q.numIdx("d1"), 70); }); run<sat::Ways>(P(r + ",\"d1\":70"), bass, bass, c, d);
        check(w + ": a dial turned while it plays reaches its curve", apart(a, c, 48000) < 1e-3, apart(a, c, 48000));
    }
    { run<sat::Ways>(P("\"route\":\"ms\",\"d3\":90,\"m3\":\"fuzz\""), bass, bass, a, b); run<sat::Ways>(P("\"route\":\"ms\""), bass, bass, c, d); check("ms: High's curve touches only the sides", apart(a, c) < 1e-6 && a == b, apart(a, c)); }
    for (std::string sq : {"", ",\"_sq\":\"clean\"", ",\"_sq\":\"eco\""}) for (std::string w : {"bands", "row", "side", "ms"}) for (int note : {33, 45, 64, 81}) {   // what rings: noise in, the loudest near the note
        const std::string r = "\"route\":\"" + w + "\"" + sq + ",\"d1\":0,\"d2\":0,\"d3\":0,\"fb\":80,\"fbn\":" + std::to_string(note);
        const double f0 = 440 * std::pow(2., (note - 69) / 12.); double best = 0, at = 0, half = 0;   // a tone in steps past the note, and one halfway to the next overtone
        const auto gain = [&](double hz) { Buf t((size_t)(.5 * SR)); for (size_t i = 0; i < t.size(); i++) t[i] = (float)(.05 * std::sin(2 * M_PI * hz * (double)i / SR)); run<sat::Ways>(P(r), t, t, a, b); return harm(a, hz, 12000, 24000); };
        for (double ct = -60; ct <= 60; ct += 10) { const double e = gain(f0 * std::pow(2., ct / 1200)); if (e > best) { best = e; at = ct; } }
        half = gain(f0 * 1.5); check(w + sq + ": rings on note " + std::to_string(note) + ", cents off", std::fabs(at) <= 10 && db(best / half) > 4, at); if (db(best / half) <= 4) printf("     only %.1f dB over halfway\n", db(best / half));
    }
    for (std::string w : {"bands", "row"}) {
        const std::string r = "\"route\":\"" + w + "\",\"d1\":60,\"d2\":60,\"d3\":60,\"fb\":100"; run<sat::Ways>(P(r), bass, other, a, b); check(w + ": full feedback stays bounded", finite(a) && peak(a) < 2.5, peak(a));
        { Buf e = bass, f = other; e.resize(240000, 0.f); f.resize(240000, 0.f); Buf q, u; run<sat::Ways>(P(r), e, f, q, u); check(w + ": and is gone after the sound, dB", db(rms(q, 192000, 240000)) < -80, db(rms(q, 192000, 240000))); }
        run<sat::Ways>(P(r), bass, other, c, d, 37); check(w + ": with feedback nearly the same at blocks of 37, dB", std::fabs(db(rms(c, 0, 96000) / rms(a, 0, 96000))) < .5, db(rms(c, 0, 96000) / rms(a, 0, 96000)));
        run<sat::Ways>(P("\"route\":\"" + w + "\",\"d1\":60,\"d2\":60,\"d3\":60"), bass, other, c, d); printf("     feedback makes it %.1f dB louder\n", db(rms(a, 0, 96000) / rms(c, 0, 96000)));
    }
    { const Buf z(48000, 0.f); run<sat::Ways>(P("\"fb\":100,\"route\":\"row\",\"d1\":100,\"d2\":100,\"d3\":100"), z, z, a, b); check("silence stays silence", peak(a) == 0, peak(a)); }
    {   Buf t((size_t)(2 * SR)); for (size_t i = 0; i < t.size(); i++) t[i] = (float)(.2 * std::sin(2 * M_PI * 110 * (double)i / SR)); const size_t h = 48000;
        for (auto& m : std::vector<std::pair<std::string, double>>{{"fb", 70}, {"fbn", 57}, {"mix", 30}, {"l1", -12}, {"d2", 60}}) {
            const std::string base = P(std::string("\"route\":\"row\"") + (m.first == "fbn" ? ",\"fb\":50" : "")); run<sat::Ways>(base, t, t, a, b); double calm = step(a, h - 9000, h); run<sat::Ways>(base.substr(0, base.size() - 1) + ",\"" + m.first + "\":" + std::to_string(m.second) + "}", t, t, a, b); calm = std::max(calm, step(a, h, h + 9000));
            run<sat::Ways>(base, t, t, a, b, 128, [&](sat::Ways& q, size_t i) { if (i == h) q.setNum(q.numIdx(m.first), m.second); }); check("no click when moved: " + m.first, step(a, h - 100, h + 9000) < calm * 4 + 2e-3, step(a, h - 100, h + 9000) / calm); }
    }
    for (double sr : {44100., 96000., 192000.}) { run<sat::Ways>(P("\"route\":\"row\",\"fb\":60"), bass, other, a, b, 128, {}, sr); check("runs at " + std::to_string((int)sr), finite(a) && rms(a) > .005, rms(a)); }
    for (std::string w : {"bands", "row", "side", "ms"}) { const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 4; i++) run<sat::Ways>(P("\"route\":\"" + w + "\",\"fb\":" + (w == "bands" ? "0" : "50")), bass, other, a, b); printf("     %s: %.2f %% of a core\n", w.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 12 * 100); }
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--wav")) for (std::string w : {"bands", "row", "side", "ms"}) { run<sat::Ways>(P("\"route\":\"" + w + "\",\"d1\":35,\"d2\":35,\"d3\":35,\"fb\":60,\"fbn\":45,\"out\":-10"), bass, other, a, b); wav(std::string(argv[i + 1]) + "/sat-" + w + ".wav", a, b); }
    printf("%d of %d passed\n", total - fails, total);
    return fails ? 1 : 0;
}
