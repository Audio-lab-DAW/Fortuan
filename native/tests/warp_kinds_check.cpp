// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A warped clip with a kind for every piece, their settings, a pitch line and hits set by hand (engine/jobs/aj_stretch.h).
#include <cstdio>
#include "../engine/jobs/aj_stretch.h"
using namespace al::aj;
static int bad = 0;
static void check(bool ok, const char* what, double v = 0) { printf("%s  %s (%.4g)\n", ok ? "ok  " : "FAIL", what, v); if (!ok) bad++; }
static const double SR = 48000;
static std::vector<float> sine(double f, double secs) { std::vector<float> x((size_t)(secs * SR)); for (size_t i = 0; i < x.size(); i++) x[i] = (float)(.3 * std::sin(2 * M_PI * f * (double)i / SR)); return x; }
static std::vector<float> clicks(double every, double secs) {
    std::vector<float> x((size_t)(secs * SR)); unsigned r = 1;
    for (size_t i = 0; i < x.size(); i++) { const double t = std::fmod((double)i / SR + 1e-9, every); r = r * 1664525u + 1013904223u; x[i] = (float)(((double)(r >> 8) / 8388608. - 1) * .7 * std::exp(-t * 40) + 1e-4); }
    return x;
}
static double pitch(const std::vector<float>& x, double a, double b) { int n = 0; size_t i = (size_t)(a * SR), z = (size_t)(b * SR); double p0 = -1, p1 = 0; for (; i + 1 < z; i++) if (x[i] <= 0 && x[i + 1] > 0) { p1 = (double)i + x[i] / (x[i] - x[i + 1]); if (p0 < 0) p0 = p1; else n++; } return n * SR / (p1 - p0); }
static double off(const std::vector<float>& a, const std::vector<float>& b, double from, double to, double shift = 0) { double m = 0; for (size_t i = (size_t)(from * SR); i < (size_t)(to * SR); i++) m = std::max(m, std::fabs((double)a[i] - b[i + (size_t)std::lround(shift * SR)])); return m; }
static double level(const std::vector<float>& x, double a, double b) { double e = 0; size_t i = (size_t)(a * SR), z = (size_t)(b * SR); for (size_t k = i; k < z; k++) e += x[k] * x[k]; return std::sqrt(e / (double)(z - i)); }

int main() {
    const std::vector<float> s = sine(440, 6), d = clicks(.5, 8);
    const std::vector<const float*> S{s.data()}, D{d.data()};
    const std::vector<Pt> longer{{0, 0}, {6, 9}};
    for (const char* m : {"", "ton", "tex", "beats", "pitch", "cx"}) {
        How h; h.mode = m; const Chs a = stretch(S, s.size(), SR, longer, m, ""), b = stretch(S, s.size(), SR, longer, h);
        check(a.size() == 1 && a[0].size() == 9 * SR && a[0] == b[0], (std::string("one kind, ") + m + ": as before").c_str());
    }
    {   // the middle is not stretched: Complex gives the recording itself there, and nothing breaks at the borders
        const std::vector<Pt> p{{0, 0}, {2, 3}, {4, 5}, {6, 6}}; const Chs o = stretch(S, s.size(), SR, p, "cx", "");
        check(off(o[0], s, 3.0, 4.98, -1) < 1e-6, "an untouched piece is the recording", off(o[0], s, 3.0, 4.98, -1));
        check(std::fabs(pitch(o[0], .5, 2.5) - 440) < 1 && std::fabs(pitch(o[0], 5.3, 5.8) - 440) < 2, "the pieces beside it keep their pitch", pitch(o[0], 5.3, 5.8));
        double j = 0; for (size_t i = 1; i < o[0].size(); i++) j = std::max(j, std::fabs((double)o[0][i] - o[0][i - 1])); check(j < .06, "no jump at a border", j);
    }
    {   // a kind for every piece: the hits stay in their places through all of them
        How h; h.mode = "beats"; h.kinds = {{0, "beats"}, {2, "cx"}, {4, "pitch"}, {6, ""}}; const std::vector<Pt> p{{0, 0}, {2, 3}, {4, 6}, {6, 9}, {8, 12}};
        const Chs o = stretch(D, d.size(), SR, p, h); double worst = 0;
        for (int k = 1; k < 16; k++) { const double t = k * .75; double pk = 0, at = 0; for (size_t i = (size_t)((t - .06) * SR); i < (size_t)((t + .06) * SR); i++) if (std::fabs(o[0][i]) > pk) { pk = std::fabs(o[0][i]); at = (double)i / SR; } worst = std::max(worst, std::fabs(at - t)); }
        check(worst < .03, "hits on their places in Beats, Complex and Re-Pitch", worst);
        const Chs b = stretch(D, d.size(), SR, p, "beats", ""); check(off(o[0], b[0], .1, 2.9) < 1e-6, "its Beats piece is Beats", off(o[0], b[0], .1, 2.9));
        const Chs r = stretch(D, d.size(), SR, p, "pitch", ""); check(off(o[0], r[0], 6.1, 8.9) < 1e-3, "its Re-Pitch piece is Re-Pitch", off(o[0], r[0], 6.1, 8.9));
    }
    for (const char* m : {"cx", "beats", ""}) {   // the pitch line: up an octave from the third second on
        How h; h.mode = m; h.line = {{0, 0}, {0, 4}, {12, 4.01}, {12, 9}}; const Chs o = stretch(S, s.size(), SR, longer, h);
        check(std::fabs(pitch(o[0], 1, 3.5) - 440) < 3, (std::string("pitch line, before: ") + m).c_str(), pitch(o[0], 1, 3.5));
        check(std::fabs(pitch(o[0], 5, 8) - 880) < 6, (std::string("pitch line, after: ") + m).c_str(), pitch(o[0], 5, 8));
    }
    {   // what is set by hand
        const std::vector<Pt> p{{0, 0}, {8, 12}}; How h; h.mode = "beats"; h.gap = "o"; const Chs o = stretch(D, d.size(), SR, p, h), loop = stretch(D, d.size(), SR, p, "beats", "");
        check(level(o[0], 1.35, 1.48) < level(loop[0], 1.35, 1.48), "Beats: silence in the gaps", level(o[0], 1.35, 1.48));
        h.gap = ""; h.env = 30; check(level(stretch(D, d.size(), SR, p, h)[0], 1.05, 1.45) < .5 * level(loop[0], 1.05, 1.45), "Beats: a short hit");
        h.env = 100; h.cut = {1.0, 1.5}; check(hitsOf(D, d.size(), SR, h).size() + 2 == hitsOf(D, d.size(), SR, How{}).size(), "two hits taken away");
        h.add = {1.25}; check(hitsOf(D, d.size(), SR, h).size() + 1 == hitsOf(D, d.size(), SR, How{}).size(), "one hit set");
        std::vector<float> n = d; for (size_t i = 0; i < n.size(); i++) n[i] += .1f * s[i % s.size()]; const std::vector<const float*> Nn{n.data()};
        How t; t.mode = "cx"; const double whole = level(stretch(Nn, n.size(), SR, p, t)[0], 1.3, 1.47); t.tight = .8; const double less = level(stretch(Nn, n.size(), SR, p, t)[0], 1.3, 1.47);
        check(less < .3 * whole, "Tighten: the sound between two hits dies away", less / whole);
    }
    {   // Auto listens
        How h; h.mode = "auto"; const auto k = kindsOf(D, d.size(), SR, {{0, 0}, {8, 12}}, h, hitsOf(D, d.size(), SR, h)), q = kindsOf(S, s.size(), SR, longer, h, hitsOf(S, s.size(), SR, h));
        check(k[0] == "beats" && q[0] == "cx", "Auto: hits get Beats, a tone Complex");
    }
    printf(bad ? "%d FAILED\n" : "all good\n", bad); return bad ? 1 : 0;
}
