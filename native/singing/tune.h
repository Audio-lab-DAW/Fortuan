// SPDX-License-Identifier: GPL-3.0-or-later
// Melodies, harmonies and rap flows that fit a song's chords, and who sings them (28 Dec 2026, wave 1 of the vocals). Plain rules, no
// network and nothing random: the same words, chords and idea give the same melody. std only and header only: the app writes notes
// with it, the instrument (native/instruments/vox.h) works out its harmonies, answers and spot doubles with it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "words.h"

namespace al {
namespace vox {

// the notes that fit at a beat: 12 bits, bit i = pitch class i. chord 0: no chord is known there
struct Fits {
    struct At { double b; uint16_t scale, chord; };
    std::vector<At> at; uint16_t scale = 0xFFF; int root = -1;
    const At* step(double b) const { const At* s = nullptr; for (const At& a : at) { if (a.b > b + 1e-6) break; s = &a; } return s; }
    uint16_t scaleAt(double b) const { const At* s = step(b); return s && s->scale ? s->scale : scale; }
    uint16_t chordAt(double b) const { const At* s = step(b); return s ? s->chord : 0; }
    static bool in(uint16_t m, int p) { return m >> ((p % 12 + 12) % 12) & 1; }
    // 2: a note of the chord (of the scale, where no chord is known), 1: of the scale, 0: neither
    int kind(double b, int p) const { const uint16_t c = chordAt(b); if (c ? in(c, p) : in(scaleAt(b), p)) return 2; return in(scaleAt(b), p) ? 1 : 0; }
};

struct Sung {                       // one sung note
    double b = 0, l = 1, m = 60;    // song beats, semitones (parts of one too)
    std::string ph, text;           // its sounds ("S IH1 NG") and letters; no sounds: the vowel before goes on
    int line = 0, wi = 0; bool stress = true, sung = true, acc = false;
    double loud = .8, scoop = 1, vib = 1, bend = 0; bool bends = false;   // bend: where a rapped note ends, in semitones
    bool rap = false; int take = 0, from = -1;                             // from: the caller's own number of the note it was made of
};
inline Sung sungOf(const Syllable& s) { Sung n; n.ph = s.sounds(); n.text = s.text; n.line = s.line; n.wi = s.wi; n.stress = s.stress; return n; }

struct Person { const char *id, *name, *about; double cm, press, breath, rasp, lo, hi, talk, vib, rate; };   // press .. rasp 0..1, vib in semitones, talk: the pitch they rap at
inline const std::vector<Person>& people() {
    static const std::vector<Person> P = {{"mira", "Mira", "Clear and light", 14.3, .5, .2, 0, 57, 76, 55, .4, 5.8}, {"juno", "Juno", "Breathy, close", 14.7, .24, .75, 0, 55, 74, 53, .25, 5.4}, {"sol", "Sol", "Strong, wide open", 14.9, .85, .08, .05, 55, 77, 54, .6, 5.7},
        {"teo", "Teo", "Warm and high", 16.6, .52, .22, 0, 48, 67, 46, .4, 5.5}, {"bruno", "Bruno", "Deep and calm", 17.8, .45, .25, 0, 41, 60, 41, .35, 5.1}, {"ash", "Ash", "Rough and raw", 16.2, .75, .3, .3, 47, 67, 47, .3, 5.5}};
    return P;
}
inline const Person* personOf(const std::string& id) { for (const Person& p : people()) if (id == p.id) return &p; return nullptr; }

// how light a place in the beat is: 1 and 3 weigh most
inline double lightness(double b) { const double r = b - std::floor(b + 1e-9); auto at = [r](double x) { return std::fabs(r - x) < .02; }; return r < .01 ? ((long long)std::llround(b) & 1 ? .4 : 0) : at(.5) ? 1 : at(1. / 3) || at(2. / 3) ? 1.2 : 2; }

struct Placing { double anchor = -1e9, off = 0, stretch = 1, early = 0; };   // anchor: the beat for the last stressed syllable; stretch: how much longer a stressed one lasts
// where each syllable falls: the cheapest way through the grid from `from` to `to`
inline std::vector<double> setBeats(const Line& S, double from, double to, double grid, const Placing& w = {}) {
    const int n = (int)S.size(); if (!n) return {};
    auto count = [&] { return (int)std::floor((to - from) / grid + 1e-6) + 1; };
    int slots = count(); while (slots < n) { grid /= 2; slots = count(); }
    int la = -1; for (int i = 0; i < n; i++) if (S[(size_t)i].stress) la = i;
    const double ideal = (slots - 1.) / std::max(1, n - 1); const size_t W = (size_t)slots; std::vector<double> D((size_t)n * W, 1e9); std::vector<int> B((size_t)n * W, 0);
    const bool anchored = w.anchor > -1e8;
    auto cost = [&](int i, int k) { const double b = from + k * grid, l = lightness(b + w.off); double c = S[(size_t)i].stress ? l * 1.5 : (2 - l) * .45; if (anchored && i == la) c += std::fabs(b - w.anchor) * 6; return c; };
    for (int k = 0; k <= std::min(slots - n, (int)std::ceil(ideal)); k++) D[(size_t)k] = cost(0, k) + k * (.6 - w.early);
    for (int i = 1; i < n; i++) {
        const double id = ideal * (S[(size_t)i - 1].stress ? w.stretch : 1 / w.stretch) * (S[(size_t)i].wi == S[(size_t)i - 1].wi ? .85 : 1);
        for (int k = i; k < slots - (n - 1 - i); k++) { const double at = cost(i, k); double& d = D[(size_t)i * W + (size_t)k];
            for (int p = i - 1; p < k; p++) { const double g = k - p, c = D[(size_t)(i - 1) * W + (size_t)p] + at + .55 * (g - id) * (g - id) / std::max(1., ideal); if (c < d) { d = c; B[(size_t)i * W + (size_t)k] = p; } } }
    }
    int k = 0; double best = 1e18; for (int q = 0; q < slots; q++) { const double c = D[(size_t)(n - 1) * W + (size_t)q] + (anchored ? 0 : (slots - 1 - q) * .35); if (c < best) { best = c; k = q; } }
    std::vector<double> o((size_t)n); for (int i = n - 1; i >= 0; i--) { o[(size_t)i] = from + k * grid; k = B[(size_t)i * W + (size_t)k]; }
    return o;
}

enum Idea { CATCHY, SOARING, CLOSE };           // small steps that come back; long notes that open up high; low and calm
enum FlowIdea { ON_BEAT, OFF_BEAT, TRIPLETS };

// the lines over `len` beats from beat `from` on, sung between the notes lo and hi. seed: another one of the same kind
inline std::vector<Sung> melody(const std::vector<Line>& lines, const Fits& F, Idea idea, double lo, double hi, double from, double len, int seed = 0) {
    std::vector<Sung> N; if (lines.empty() || !(len > 0)) return N;
    const double per = len / (double)lines.size(), mid = lo + (hi - lo) * (idea == CATCHY ? .46 : idea == SOARING ? .62 : .3), amp = idea == CATCHY ? 4.4 : idea == SOARING ? 5 : 2;
    for (size_t li = 0; li < lines.size(); li++) {
        const double a = from + (double)li * per, tail = std::min(per * .3, per >= 8 ? 1.75 : 1.); Placing w; w.stretch = idea == SOARING ? 1.35 : 1.08; w.early = idea == CLOSE ? .3 : 0;
        const std::vector<double> at = setBeats(lines[li], a + (idea == CLOSE ? .5 : 0), a + per - tail, .5, w);
        for (size_t i = 0; i < at.size(); i++) { Sung n = sungOf(lines[li][i]); n.line = (int)li; n.b = at[i];
            n.l = i + 1 < at.size() ? std::min(at[i + 1] - at[i], idea == CLOSE ? 1.5 : 2.5) : std::max(.25, std::min(a + per - .5 - at[i], idea == SOARING ? 2.5 : 1.75)); n.loud = n.stress ? .86 : .74; N.push_back(n); }
    }
    std::vector<int> C; uint16_t any = F.scale; for (auto& s : F.at) any |= s.scale; for (int m = (int)std::ceil(lo); m <= hi; m++) if (Fits::in(any, m)) C.push_back(m);
    if (C.empty() || N.empty()) return N;
    const double PI = 3.14159265358979; auto shape = [&](double u, int li) { return idea == CATCHY ? std::sin(u * PI * 2.2 + .4 + seed * 1.3) * (1 - .25 * (li % 2)) + (li % 2 ? .25 : 0) : idea == SOARING ? std::sin(std::min(1., u * 1.15) * PI * .85 + seed * .5) * 1.5 - .6 + (li % 2) * .25 : std::cos(u * PI * (1.5 + seed * .4)) * .8 - .2 * (li % 2); };
    std::vector<double> D; std::vector<std::vector<int>> back;
    for (size_t i = 0; i < N.size(); i++) {             // the cheapest walk over the scale
        const Sung& n = N[i]; const double u = (n.b - from - n.line * per) / per, tg = mid + amp * shape(u, n.line), w = n.l * (n.stress ? 1.3 : .8) * (lightness(n.b) < 1 ? 1.3 : .8); const uint16_t ch = F.chordAt(n.b);
        std::vector<double> cur(C.size()); std::vector<int> bk(C.size(), 0);
        for (size_t j = 0; j < C.size(); j++) {
            const int m = C[j], k = F.kind(n.b, m); const bool clash = k < 2 && Fits::in(ch, m - 1);
            double c = .16 * (m - tg) * (m - tg) + (k == 2 ? 0 : 1.7 * w) + (clash ? 1.6 * w : 0) + (k ? 0 : 6);
            if (i + 1 == N.size() && k != 2 && (F.root < 0 || (m - F.root) % 12)) c += 4;
            if (i) { double b = 1e18; for (size_t q = 0; q < C.size(); q++) { const int d = std::abs(m - C[q]); const double x = D[q] + (d == 0 ? (idea == CLOSE ? .25 : .7) : d <= 2 ? .05 : d <= 5 ? .75 : d <= 7 ? (idea == SOARING ? 1.2 : 2.4) : 5) * (N[i - 1].line != n.line ? .5 : 1); if (x < b) { b = x; bk[j] = (int)q; } } c += b; }
            cur[j] = c;
        }
        D = cur; back.push_back(bk);
    }
    size_t j = (size_t)(std::min_element(D.begin(), D.end()) - D.begin()); for (size_t i = N.size(); i-- > 0;) { N[i].m = C[j]; j = (size_t)back[i][j]; }
    return N;
}
// how well a melody fits: how many of its long and strong notes sit on the chord, of how many
inline std::pair<int, int> fitOf(const std::vector<Sung>& N, const Fits& F) { int a = 0, b = 0; for (auto& n : N) { if (n.l < .75 && !(n.sung && n.stress)) continue; b++; a += F.kind(n.b, (int)std::lround(n.m)) == 2; } return {a, b}; }
// a second voice above (dir 1) or below (-1): the nearest note of the chord, or of the scale for a short note
inline std::vector<Sung> harmony(std::vector<Sung> N, const Fits& F, int dir) {
    bool any = false; double prev = 0;
    for (Sung& n : N) {
        const int me = (int)std::lround(n.m); int best = me + dir * 4; double c = 1e9;
        for (int d = 3; d <= 9; d++) { const int m = me + dir * d, k = F.kind(n.b, m); if (!k) continue; const double x = (k == 2 ? 0 : n.l >= .75 ? 3 : .8) + std::abs(d - 4) * .5 + (any ? std::fabs(m - prev) * .12 : 0); if (x < c) { c = x; best = m; } }
        prev = best; any = true; n.m = best + (n.m - me);
    }
    return N;
}
// rap: a bar a line from beat `from` on, the rhyme on the bar's fourth beat, accents a few steps up from the pitch one talks at
inline std::vector<Sung> flow(const std::vector<Line>& lines, FlowIdea idea, double talk, double from, int seed = 0) {
    std::vector<Sung> N;
    for (size_t li = 0; li < lines.size(); li++) {
        const Line& S = lines[li]; const double a = from + (double)li * 4; Placing w; w.anchor = a + 3; w.off = idea == OFF_BEAT ? .5 : 0; w.stretch = 1.05; w.early = .2;
        const std::vector<double> at = setBeats(S, a, a + 3.67, idea == TRIPLETS ? 1. / 3 : .25, w); size_t la = S.size(); for (size_t i = 0; i < S.size(); i++) if (S[i].stress) la = i;
        for (size_t i = 0; i < at.size(); i++) { const double nx = i + 1 < at.size() ? at[i + 1] : a + 4; const bool end = i == la; Sung n = sungOf(S[i]); n.line = (int)li; n.rap = true; n.b = at[i]; n.l = std::min(nx - at[i], end ? .85 : .5) * .96;
            n.m = talk + (n.stress ? ((int)i % 5 == seed % 5 ? 4 : 2.4) : 0) + (end ? (li % 2 ? -1 : 3) : 0) - (double)i * .12; n.acc = n.stress; n.loud = n.stress ? .95 : .72; if (end) { n.bends = true; n.bend = li % 2 ? -4 : -2.4; } N.push_back(n); }
    }
    return N;
}
// the last word of every line, for a double that only joins there
inline std::vector<Sung> lineEnds(const std::vector<Sung>& N) {
    std::vector<Sung> o; auto last = [&](int line) { int w = -1; for (auto& n : N) if (n.line == line && n.sung) w = n.wi; return w; };
    int w = -1; for (auto& n : N) { if (n.sung) w = n.line * 4096 + n.wi; if (w >= 0 && w == n.line * 4096 + last(n.line)) o.push_back(n); }
    return o;
}
// are these notes counted in threes: more of them start a third of a beat in than a quarter or a half
inline bool tripletGrid(const std::vector<Sung>& N) {
    int three = 0, four = 0;
    for (const Sung& n : N) { const double r = n.b - std::floor(n.b + .02); auto at = [r](double x) { return std::fabs(r - x) < .02; }; three += at(1. / 3) || at(2. / 3); four += at(.25) || at(.5) || at(.75); }
    return three > four;
}
// an answer: the last word once more in the gap behind its line, where there is room. end: where the last line's room ends
inline std::vector<Sung> answers(const std::vector<Sung>& N, double up, double end) {
    std::vector<Sung> out; const std::vector<Sung> E = lineEnds(N);
    for (size_t i = 0; i < E.size();) {
        size_t j = i; while (j < E.size() && E[j].line == E[i].line) j++;
        double room = end; for (auto& n : N) if (n.b > E[j - 1].b + 1e-6 && n.line != E[i].line) { room = std::min(room, n.b); }
        const double from = E[j - 1].b + std::min(E[j - 1].l, .75) + .05, each = std::min(.45, (room + .1 - from) / (double)(j - i));
        if (each >= .2) for (size_t k = i; k < j; k++) { Sung n = E[k]; n.b = from + (double)(k - i) * each; n.l = each * .95; n.m += up; n.loud = .7; out.push_back(n); }
        i = j;
    }
    return out;
}

}  // namespace vox
}  // namespace al
