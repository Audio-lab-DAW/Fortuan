// SPDX-License-Identifier: GPL-3.0-or-later
// Throat sings words (28 Dec 2026, wave 1 of the vocals): what thrt.cpp plays while its track has words. The song's scene hands over the
// sung notes in song beats ("vs", made by model/vocals.h), so a singer knows what comes: the consonants of a word lie before its beat, a
// vowel lasts until the next word needs the mouth, a breath fits before a phrase. A track without words never comes here.
//
//   Phones    the sounds of one syllable as places of the mouth
//   Part      the notes one singer sings, and who and where they are (lead, double, harmony ...)
//   Line      one singer: plans a note a moment ahead, moves the mouth, bends the pitch like a person, and is the tube that sounds
//   Choir     the score read from the settings: which singers there are and what each of them sings
//   Ready     the lines a voice network has sung (engine/core/sung_shelf.h). With a real singer nothing else is heard: a line that
//             is not sung yet is silent, and a line that was edited goes on in its last version until the new one is there
//
// A Line works in pieces of 32 samples (64 at 96 kHz), from the song's own beat, so a tempo change or a turned knob is heard at once.
// No allocation after read(); nothing is drawn by chance: the same song gives the same take every time.
#pragma once
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "../dsp/al_dsp.h"
#include "../dsp/al_halfband.h"
#include "../dsp/al_v2.h"
#include "../dsp/al_widesinc.h"
#include "../engine/core/glottis.h"
#include "../engine/core/json_value.h"
#include "../engine/core/song_notes.h"
#include "../engine/core/sung_shelf.h"
#include "../engine/core/tract.h"
#include "../singing/tune.h"
#include "inst_dsp.h"

namespace al {
namespace inst {
namespace sung {

// ---- sounds as places of the mouth: tongue front, tongue low, lips, tongue tip (tract::Mouth's numbers). A second place: it glides there
struct Vow { const char* id; float a[4], b[4]; bool two; };
inline const Vow* vowels(int& n) {
    static const Vow V[] = {{"AH", {.42f, .72f, .56f, 0}, {}, false}, {"IY", {1, 0, .58f, 0}, {}, false}, {"IH", {.9f, .3f, .55f, 0}, {}, false}, {"EH", {.9f, .62f, .58f, 0}, {}, false}, {"AE", {.93f, .95f, .68f, 0}, {}, false}, {"AA", {.1f, 1, .65f, 0}, {}, false},
        {"AO", {.05f, .72f, .5f, 0}, {}, false}, {"UH", {.18f, .28f, .46f, 0}, {}, false}, {"UW", {.05f, 0, .43f, 0}, {}, false}, {"ER", {.5f, .42f, .48f, .42f}, {}, false},
        {"AY", {.25f, 1, .65f, 0}, {.92f, .22f, .56f, 0}, true}, {"AW", {.3f, 1, .65f, 0}, {.05f, .22f, .42f, 0}, true}, {"EY", {.92f, .5f, .57f, 0}, {1, .08f, .57f, 0}, true}, {"OW", {.1f, .55f, .48f, 0}, {.02f, .12f, .41f, 0}, true}, {"OY", {.03f, .6f, .45f, 0}, {.92f, .2f, .55f, 0}, true}};
    n = (int)(sizeof V / sizeof *V); return V;
}
constexpr float AS = -1;   // as the vowel beside it has it
// front, low, lips, tip, nose, back of the tongue, voice, hiss, air, loud; how long it takes in seconds; stop: the way is shut and bursts open
struct Con { const char* id; float x[10]; float sec; bool stop, voiced; };
inline const Con* consonants(int& n) {
    static const Con C[] = {{"P", {AS, AS, 0, 0, 0, 0, 0, 0, 0, 1}, .075f, true, false}, {"B", {AS, AS, 0, 0, 0, 0, .5f, 0, 0, 1}, .06f, true, true}, {"T", {.6f, .35f, AS, 1, 0, 0, 0, 0, 0, 1}, .07f, true, false}, {"D", {.6f, .35f, AS, 1, 0, 0, .5f, 0, 0, 1}, .05f, true, true},
        {"K", {.4f, .3f, AS, 0, 0, .985f, 0, 0, 0, 1}, .075f, true, false}, {"G", {.4f, .3f, AS, 0, 0, .985f, .5f, 0, 0, 1}, .06f, true, true}, {"M", {AS, AS, 0, 0, 1, 0, .9f, 0, 0, .9f}, .075f, false, true}, {"N", {.6f, .4f, AS, 1, 1, 0, .9f, 0, 0, .9f}, .065f, false, true}, {"NG", {.3f, .3f, AS, 0, 1, .97f, .9f, 0, 0, .9f}, .08f, false, true},
        {"S", {.7f, .25f, .55f, .84f, 0, 0, 0, 1.1f, 0, 1}, .11f, false, false}, {"Z", {.7f, .25f, .55f, .84f, 0, 0, .45f, .5f, 0, 1}, .085f, false, true}, {"SH", {.8f, .2f, .42f, .74f, 0, 0, 0, .6f, 0, 1}, .115f, false, false}, {"ZH", {.8f, .2f, .42f, .74f, 0, 0, .5f, .4f, 0, 1}, .08f, false, true},
        {"F", {AS, AS, .055f, 0, 0, 0, 0, .75f, 0, 1}, .095f, false, false}, {"V", {AS, AS, .075f, 0, 0, 0, .6f, .35f, 0, 1}, .06f, false, true}, {"TH", {.6f, .35f, .55f, .88f, 0, 0, 0, .45f, 0, 1}, .09f, false, false}, {"DH", {.6f, .35f, .55f, .86f, 0, 0, .7f, .22f, 0, 1}, .045f, false, true},
        {"L", {.35f, .6f, AS, .8f, 0, 0, .95f, 0, 0, .92f}, .065f, false, true}, {"R", {.45f, .35f, .38f, .55f, 0, 0, .95f, 0, 0, .92f}, .07f, false, true}, {"W", {0, .02f, .2f, 0, 0, 0, .95f, 0, 0, .92f}, .07f, false, true}, {"Y", {1, 0, .56f, 0, 0, 0, .95f, 0, 0, .92f}, .06f, false, true}, {"HH", {AS, AS, AS, 0, 0, 0, 0, 0, 1, .8f}, .07f, false, false}};
    n = (int)(sizeof C / sizeof *C); return C;
}
enum { cP, cB, cT, cD, cK, cG, cM, cN, cNG, cS };

struct Phones {
    static constexpr int kMost = 6; int8_t on[kMost] = {}, co[kMost] = {}; int8_t nOn = 0, nCo = 0, v = 0;
    static Phones of(const std::string& text) {
        Phones p; int nv, nc; const Vow* V = vowels(nv); const Con* C = consonants(nc); bool seen = false; size_t i = 0;
        auto add = [&](const char* id) { for (int c = 0; c < nc; c++) if (!std::strcmp(C[c].id, id)) { int8_t& n = seen ? p.nCo : p.nOn; if (n < kMost) (seen ? p.co : p.on)[n++] = (int8_t)c; } };
        while (i < text.size()) {
            size_t j = text.find(' ', i); if (j == std::string::npos) j = text.size();
            std::string s = text.substr(i, j - i); i = j + 1; if (s.empty()) continue;
            if (s == "CH") { add("T"); add("SH"); continue; } if (s == "JH") { add("D"); add("ZH"); continue; }
            if (s.back() >= '0' && s.back() <= '9') s.pop_back();
            bool vowel = false; for (int v = 0; v < nv; v++) if (s == V[v].id) { if (!seen) p.v = (int8_t)v; vowel = seen = true; }
            if (!vowel) add(s.c_str());
        }
        return p;
    }
};

struct Note {
    double b = 0, e = 1; float m = 60; Phones ph; bool sung = true, stress = true, rap = false;
    float loud = .8f, scoop = 1, vib = 1, bend = 0, late = 0; bool bends = false; uint32_t seed = 1;   // late: seconds this take is behind the beat
    int line = 0, wi = 0, take = 0; int ps = -1, nps = 0; float askSc = 1, askVb = 1;                           // a drawn pitch: points in Part::pts; slide and vibrato as they are set in the song
};
enum Role { LEAD, DOUBLE, HARMONY, ANSWER };
struct Part {
    std::vector<Note> n; std::vector<std::string> said;   // said: the sounds of each note as they are written, for a network
    struct Pt { float t, st; bool eased; }; std::vector<Pt> pts;
    Role role = LEAD; float pan = 0, dist = 0, cents = 0, loose = 1, noise = 1; double longer = 1; bool dry = false, own = false; vox::Person who{}; uint32_t seed = 1; float gain = 1; int id = 0;   // id: the singer's in vox.crew, 0 = none
    // how loud and how bright it is from where it stands. back: the whole vocal further away, 0..1
    double away(double back) const { return dist + (1 - dist) * back; }
    static float loudAt(double d) { return (float)std::pow(1 - .72 * d, 1.5); }
    static double topAt(double d) { return d > .1 ? std::min(20000.0, 20000 * std::pow(1 - d * .8, 1.6) + 1500) : 20000; }
    float slide(const Note& q, double x) const {   // the drawn line at 0..1 of the note, in semitones (as scene_load.h reads a glide)
        if (q.nps <= 0) return 0; const Pt* p = &pts[(size_t)q.ps]; if (x <= p[0].t) return p[0].st;
        for (int i = 1; i < q.nps; i++) if (x < p[i].t) { double f = (x - p[i - 1].t) / std::max(1e-6f, p[i].t - p[i - 1].t); if (p[i].eased) f = f * f * (3 - 2 * f); return (float)(p[i - 1].st + (p[i].st - p[i - 1].st) * f); }
        return p[q.nps - 1].st;
    }
};

// what the instrument's knobs say now
struct Knobs { double sr = 48000; int ct = 32; double cm = 16, walls = .15, press = .5, breath = .2, rasp = 0, human = .5, vib = .3, rate = 5.5, tune = 0, shift = 0, voice = 1, hiss = 1; };

inline uint32_t dice(uint32_t x) { x ^= x >> 15; x *= 0x85ebca6bu; x ^= x >> 13; x *= 0xc2b2ae35u; return x ^ x >> 16; }
inline float roll(uint32_t a, uint32_t b) { return (float)(int32_t)dice(a * 2654435761u + b * 40503u + 77u) * 4.656612873e-10f; }   // -1..1

class Line {
public:
    void take(const Part* p, bool keys = false) { P = p; hand = keys; hasP = false; sung = nullptr; lastPh = nullptr; stop(true); }   // keys: it only sings what is played by hand
    const Part* part() const { return P; }
    bool idle() const { return !awake; }
    // the song stands, or the line starts anew elsewhere: what is planned is forgotten, what sounds fades
    void stop(bool now = false) { nEv = nPit = 0; next = -1; cur = -1; open = false; prevEnd = -1e18; P0.gap = true; if (now) awake = false; else if (awake) hush(0); }
    // from the song beat u on; a note that sounds there comes in on its vowel
    void place(double u, double la, double lb) {
        stop(); if (!P || hand) return; A = la; B = lb; add = 0; round = B > A && u < B - 1e-6; next = -1; lastPh = nullptr;
        for (size_t i = 0; i < P->n.size(); i++) { if (endOf(P->n[i]) > u + 1e-6) { next = (int)i; break; } if (P->n[i].sung) lastPh = &P->n[i].ph; }
        if (next >= 0 && round && P->n[(size_t)next].b >= B - 1e-6) wrap();
    }
    double nextBeat() const { return open || nEv ? -1e18 : next < 0 ? 1e18 : P->n[(size_t)next].b + add; }
    const Note* now() const { return sung; }
    float mouth(int i) const { return at[i]; }
    double pitch() const { return shown; }
    double loud() const { return heard; }

    // ---- a key played by hand: one note without an end, until keyUp
    void keyDown(const Note& n, double u) { stop(); live = n; live.b = u; live.e = 1e17; isLive = true; awakeNow(n.seed); start(live, 0, u, kSec); open = true; }
    void keyUp(double u) { if (!isLive || !open) return; live.e = u; finish(live, nullptr, 0, u); open = false; }
    int key = -1; unsigned long born = 0;

    // one piece: CT samples to o. u: the song beat it starts at, bps: beats a second. mute: a finished line sounds in its place; only the
    // mouth and the pitch go on, for the picture and for the moment it is needed again
    void piece(const Knobs& K, double u, double bps, float* o, bool mute = false) {
        const int CT = K.ct; const double dt = CT / K.sr; kSec = std::max(.05, bps); human = K.human;
        if (P && !hand) plan(u);
        if (!awake) { std::memset(o, 0, sizeof(float) * (size_t)CT); return; }
        // where the mouth heads
        while (nEv && ev[0].t <= u) { std::memcpy(goal, ev[0].x, sizeof goal); tau = ev[0].tau; std::memmove(ev, ev + 1, sizeof(Ev) * (size_t)--nEv); }
        for (int j = 0; j < 10; j++) { const float q = j >= 6 && j <= 8 ? std::min(tau, .012f) : j == 9 ? .018f : tau; at[j] += (goal[j] - at[j]) * (float)(1 - std::exp(-dt / q)); }
        const double f = bend(K, u, dt);
        if (mute) { std::memset(o, 0, sizeof(float) * (size_t)CT); sect = 0; a0 = 0; inc = 0; hiss = 0; heard = heard * .9 + .035 * at[9]; }
        else { sound(K, f, o); level(K, dt, o); }
        if (!mute) { double pk = 0; for (int i = 0; i < CT; i++) pk = std::max(pk, (double)std::fabs(o[i])); heard = heard * .9 + pk * .1; }
        if (!nEv && !open && goal[9] == 0 && at[9] < 1e-4 && (rest += dt) > .12) { awake = false; heard = 0; sung = nullptr; isLive = false; } else if (goal[9] > 0) rest = 0;
    }

private:
    struct Ev { double t; float x[10]; float tau; };
    struct Pit { double t, s, e; const Note* n; bool gap; };
    static constexpr int kEv = 192, kPit = 24, RING = 512;
    const Part* P = nullptr; Ev ev[kEv]; int nEv = 0; Pit pit[kPit]; int nPit = 0; Pit P0{}; bool hasP = false;
    int next = -1, cur = -1; double add = 0, curAdd = 0, A = -1, B = -1, prevEnd = -1e18, kSec = 2, human = .5; bool open = false, awake = false, isLive = false, hand = false, round = false; Note live; const Note* sung = nullptr; const Phones* lastPh = nullptr;
    float goal[10] = {}, at[10] = {}, tau = .03f; double y = 60, vy = 0, vp = 0, rest = 0, shown = 60, heard = 0;
    // the tube
    tract::Tube tube; al::dsp::Half half; float ring[RING] = {}; int w = 0, sect = 0; bool light = false; double had = 0, ph = 0, inc = 0, jit = 0, am = 1, a0 = 0, drift = 0, driftT = 0, driftN = 0, size = 0; long cyc = 0; uint32_t rs = 1; float lp = 0, hp = 0, pn = 0, ra = 1, hiss = 0; double backW[tract::MAXS] = {};
    float rnd() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (float)(int32_t)rs * 4.656612873e-10f; }

    double endOf(const Note& n) const { return round && !isLive && n.b < B ? std::min(n.e, B) : n.e; }   // round: it goes round the loop from A to B
    int firstFrom(double b) const { for (size_t i = 0; i < P->n.size(); i++) if (P->n[i].b >= b - 1e-6) return (int)i; return -1; }
    void wrap() { const int k = firstFrom(A); if (k < 0 || P->n[(size_t)k].b >= B - 1e-6) { next = -1; return; } next = k; add += B - A; }
    // the note behind the one at `next`, round the loop
    void step() { next++; if (next >= (int)P->n.size()) { if (round) wrap(); else next = -1; } else if (round && P->n[(size_t)next].b >= B - 1e-6) wrap(); }

    void awakeNow(uint32_t seed) {
        if (awake) return;
        awake = true; rest = 0; sect = 0; hasP = false; const float rel[10] = {.4f, .5f, .5f, 0, 0, 0, 0, 0, 0, 0}; std::memcpy(goal, rel, sizeof rel); std::memcpy(at, rel, sizeof rel); tau = .03f;
        rs = dice(seed * 977u + 5u) | 1; ph = .3; inc = 0; jit = 0; am = 1; a0 = 0; cyc = 0; lp = hp = pn = 0; ra = 1; hiss = 0; vp = 0; drift = driftT = rnd(); driftN = 0; heard = 0; vy = 0; pow_ = even = 1;
    }
    // a vowel's loudness depends on where its overtones fall (11 dB from one note to the next); a singer evens most of that out by ear.
    // Only while the voice sounds: a consonant stays as loud as it is
    void level(const Knobs& K, double dt, float* o) {
        const int CT = K.ct; const double want = .58 * std::max(.05f, at[9]);
        if (at[6] > .7f && goal[6] > .7f && at[9] > .1f) {
            double s = 0; for (int i = 0; i < CT; i++) s += (double)o[i] * o[i];
            pow_ += (s / CT / (want * want) - pow_) * (1 - std::exp(-dt / .05));
        }
        const double g = std::min(2.8, std::max(.55, std::pow(std::max(1e-6, pow_), -.35))), was = even; even += (g - even) * (1 - std::exp(-dt / .04));
        for (int i = 0; i < CT; i++) o[i] *= (float)(was + (even - was) * (i + 1) / CT);
    }
    double pow_ = 1, even = 1;
    void hush(double t) { Ev e{}; std::memcpy(e.x, at, sizeof e.x); e.x[9] = 0; e.x[7] = 0; e.t = t ? t : -1e18; e.tau = .02f; put(e); }
    void put(const Ev& e) { if (nEv >= kEv) return; int i = nEv++; while (i > 0 && ev[i - 1].t > e.t) { ev[i] = ev[i - 1]; i--; } ev[i] = e; }
    void mouthAt(double t, const float* x, const float* beside, float tauS, float loud) { Ev e; e.t = t; for (int i = 0; i < 10; i++) e.x[i] = x[i] == AS ? beside[i] : x[i]; e.x[9] *= loud; e.tau = tauS; put(e); }
    float perf() const { return (float)human; }

    // the notes are planned 0.8 s before they are due: first how the one that sounds ends, then how the next begins
    void plan(double u) {
        for (int guard = 0; guard < 16; guard++) {
            if (open) {
                const Note& n = P->n[(size_t)cur]; const double e = endOf(n) + curAdd;
                if (u < e - .8 * kSec) return;
                const Note* nx = next >= 0 ? &P->n[(size_t)next] : nullptr; finish(n, nx, nx ? nx->b + add : 0, e); open = false;
            }
            if (next < 0) return;
            const Note& n = P->n[(size_t)next]; if (u < n.b + add - .75 * kSec) return;
            awakeNow(dice(P->seed * 31 + n.seed)); cur = next; curAdd = add; start(n, add, u, kSec); open = true; step();
        }
    }
    static float slotSec(const Note& n) { return n.rap ? .72f : 1.f; }
    static double onsetSec(const Note& n) { int c; const Con* C = consonants(c); double s = 0; for (int i = 0; i < n.ph.nOn; i++) s += C[n.ph.on[i]].sec * slotSec(n) * (n.ph.nOn > 1 ? .8 : 1); return s; }
    bool gapBehind(double e, const Note* nx, double nb) const { return !nx || nb - e > .08 * kSec; }

    void start(const Note& n, double off, double u, double bps) {
        int nv, nc; const Vow* V = vowels(nv); const Con* C = consonants(nc); const float pf = perf();
        const Phones* ph_ = n.sung ? &n.ph : lastPh ? lastPh : &n.ph; const Vow& v = V[ph_->v]; const bool pressed = isLive;
        const double b = n.b + off, jitter = pressed ? 0 : (n.rap ? .006 : .011) * pf * roll(n.seed, 1) * (P ? P->loose : 1) + n.late;
        const float ld = std::min(1.f, std::max(.2f, n.loud + pf * .05f * roll(n.seed, 2))) * (n.sung && !n.stress ? (n.rap ? .82f : .92f) : 1.f);
        const float beside[10] = {v.a[0], v.a[1], v.a[2], v.a[3], 0, 0, 1, 0, 0, 1};
        double t0 = b + jitter * bps; const bool first = prevEnd < -1e17; const bool mid = !pressed && b < u - .02 * bps;   // mid: placed inside a note, on its vowel
        if (mid) t0 = u;
        const double full = n.sung && !mid ? onsetSec(n) * bps : 0; double q = 1; const double room = t0 - prevEnd;
        if (!first && full > room && room > 0) q = std::max(.55, room / full);
        double t = t0 - full * q;
        if (t < u) { q = std::min(q, .75); t = u; t0 = std::max(t0, u + full * q); q = full > 0 ? (t0 - t) / full : 1; }   // the song starts right here: the word is whole and a little late
        if (n.sung && !mid && !pressed && prevEnd < t - .35 * bps && pf > .1f && !(P && P->dry) && t - .34 * bps > u) {      // a breath before the phrase
            const float in[10] = {.42f, .7f, .56f, 0, 0, 0, 0, 0, .42f * pf, .42f}, held[10] = {.42f, .6f, .56f, 0, 0, 0, 0, 0, 0, 0}; mouthAt(t - .34 * bps, in, beside, .05f, 1); mouthAt(t - .07 * bps, held, beside, .03f, 1);
        }
        const double tOn = t;
        if (full > 0) for (int i = 0; i < n.ph.nOn; i++) {
            const Con& c = C[n.ph.on[i]]; const double len = c.sec * slotSec(n) * (n.ph.nOn > 1 ? .8 : 1) * bps * q; mouthAt(t, c.x, beside, c.stop ? .011f : .017f, ld);
            if (c.stop) {
                const int k = n.ph.on[i]; const bool un = !c.voiced, afterS = i > 0 && n.ph.on[i - 1] == cS;
                const float x[10] = {c.x[0] == AS ? beside[0] : c.x[0], c.x[1] == AS ? beside[1] : c.x[1], k == cP || k == cB ? .09f : beside[2], k == cT || k == cD ? .86f : 0.f, 0, k == cK || k == cG ? .86f : 0.f, un ? 0.f : .6f, un && !afterS ? 1.5f : .5f, un && !afterS ? .5f : 0.f, 1};
                mouthAt(t + len * (un ? .62 : .8), x, beside, .006f, ld);
            }
            t += len;
        }
        beginAt = std::max(t0, u); loudNow = ld; const double d = pressed ? 8 * bps : endOf(n) + off - n.b - off; lenB = std::max(.02 * bps, d);
        vowel(beginAt, v.a, n, ld, n.sung && !mid ? .022f : .05f);
        if (!n.rap && lenB > .45 * bps && !pressed) vowel(beginAt + lenB * .3, v.a, n, std::min(1.f, ld * 1.08f), .09f);
        Pit p; p.t = beginAt - (full > 0 ? std::min(.05 * bps, (beginAt - tOn) * .5) : .03 * bps); p.s = beginAt; p.e = pressed ? 1e17 : endOf(n) + off; p.n = &n; p.gap = true;
        if (!pressed) { const Note* nx = nullptr; double nb = 0; peek(nx, nb); p.gap = gapBehind(p.e, nx, nb); }
        if (nPit < kPit) pit[nPit++] = p;
        if (n.sung) lastPh = &n.ph;
    }
    // the note after `next`, without going there
    void peek(const Note*& nx, double& nb) { const int k = next; const double a = add; if (next >= 0) step(); nx = next >= 0 ? &P->n[(size_t)next] : nullptr; nb = nx ? nx->b + add : 0; next = k; add = a; }
    void vowel(double t, const float* a, const Note& n, float ld, float tauS) { Ev e; e.t = t; const float x[10] = {a[0], a[1] * (n.rap ? 1.f : .9f + .14f * ld), a[2], a[3], 0, 0, 1, 0, 0, ld}; std::memcpy(e.x, x, sizeof x); e.tau = tauS; put(e); }

    void finish(const Note& n, const Note* nx, double nb, double e) {
        int nv, nc; const Vow* V = vowels(nv); const Con* C = consonants(nc); const Phones& ph_ = n.sung || !lastPh ? n.ph : *lastPh; const Vow& v = V[ph_.v]; const float* last = v.two ? v.b : v.a; const float ld = loudNow; const double bps = kSec;
        const bool gap = gapBehind(e, nx, nb), goesOn = nx && !nx->sung && !gap; const double d = isLive ? std::max(.05 * bps, e - beginAt) : lenB, off = e - (gap && !isLive ? (n.rap ? .02 : .03) * bps : 0);
        double sum = 0; if (!goesOn) for (int i = 0; i < ph_.nCo; i++) sum += C[ph_.co[i]].sec * (n.rap ? .68 : .85) * bps;
        const double cs = isLive ? sum : std::min(sum, d * .5), cq = sum > 0 ? cs / sum : 1; double vEnd = isLive ? e : off - cs;
        if (nx && nx->sung && !gap) vEnd = std::min(vEnd, nb - std::min(onsetSec(*nx), .16) * bps - cs);
        vEnd = std::max(vEnd, beginAt + d * .3);
        if (v.two && !goesOn) vowel(std::max(beginAt + d * .25, vEnd - std::min(.16 * bps, d * .45)), v.b, n, ld, .05f);
        else if (!n.rap && d > .45 * bps) vowel(std::min(vEnd, beginAt + d * .75), v.a, n, ld * .92f, .12f);
        double t = vEnd; const float beside[10] = {last[0], last[1], last[2], last[3], 0, 0, 1, 0, 0, 1};
        if (!goesOn) for (int i = 0; i < ph_.nCo; i++) {
            const int k = ph_.co[i]; const Con& c = C[k]; const double len = c.sec * (n.rap ? .68 : .85) * bps * cq; mouthAt(t, c.x, beside, c.stop ? .012f : .018f, ld * (gap ? .85f : 1.f));
            if (c.stop && gap && i == ph_.nCo - 1) { const float x[10] = {AS, AS, k == cP || k == cB ? .09f : last[2], k == cT || k == cD ? .86f : 0.f, 0, k == cK || k == cG ? .86f : 0.f, 0, !c.voiced ? .9f : .3f, .25f, .6f}; float y_[10]; for (int j = 0; j < 10; j++) y_[j] = j < 2 && c.x[j] != AS ? c.x[j] : x[j]; mouthAt(t + len * .75, y_, beside, .008f, ld); }
            t += len;
        }
        if (gap) { const float shut[10] = {last[0], last[1], last[2], 0, 0, 0, .4f, 0, .1f, 0}; Ev z; z.t = std::max(t + (ph_.nCo && !goesOn ? .015 * bps : 0), off); std::memcpy(z.x, shut, sizeof shut); z.tau = n.rap ? .02f : .05f; put(z); }
        prevEnd = std::max(t, vEnd);
        if (isLive) for (int i = 0; i < nPit; i++) pit[i].e = e;
        if (isLive && hasP) P0.e = e;
    }
    double beginAt = 0, lenB = 1; float loudNow = .8f;

    // the pitch: steps through a spring that swings a little past the note, a small step the wrong way before a leap, a slide into the first
    // note of a phrase, a slow vibrato on long ones
    double bend(const Knobs& K, double u, double dt) {
        const float pf = perf();
        while (nPit && pit[0].t <= u) {
            const Pit p = pit[0]; std::memmove(pit, pit + 1, sizeof(Pit) * (size_t)--nPit);
            if (!hasP || P0.gap) { y = p.n->m + (P ? P->slide(*p.n, 0) : 0) - (p.n->rap ? 0 : 1.1 * pf * p.n->scoop); vy = 0; }
            P0 = p; hasP = true; sung = p.n;
        }
        double st = y, add_ = 0;
        if (hasP) {
            const Note& n = *P0.n; const double dur = std::max(1e-3, (P0.e - P0.s) / kSec), x = std::max(0., (u - P0.s) / kSec) / std::max(.05, dur), left = (P0.e - u) / kSec; double to = n.m + (P ? P->slide(n, x) : 0); const double flat = to;
            if (n.rap) to += n.bends ? n.bend * std::min(x, 1.2) : -1.6 * std::min(x, 1.);
            else if (nPit && !P0.gap && (pit[0].t - u) / kSec < .05 && std::fabs(pit[0].n->m - n.m) > 1.5) to -= (pit[0].n->m > n.m ? 1 : -1) * .35 * pf;
            if (!n.rap && P0.gap && x > .92 && !isLive) to -= pf * .9 * std::min(1., (x - .92) / .08);
            const double w0 = n.rap ? 24 : 34.8, z = n.rap ? .9 : 1 - .42 * pf; const int steps = std::max(1, (int)std::ceil(dt / .0011)); const double h = dt / steps;
            for (int i = 0; i < steps; i++) { vy += (w0 * w0 * (to - y) - 2 * z * w0 * vy) * h; y += vy * h; }
            const double tn = n.rap ? 0 : K.tune; st = y + (flat - y) * tn;
            if (!n.rap && dur > .42) { const double in = (u - P0.s) / kSec - std::min(.32, dur * .4), on = dsp::clamp(in / .35, 0, 1) * dsp::clamp(left / .08, 0, 1); vp += dt * K.rate * (1 + .05 * std::sin(u * .9 + (P ? P->seed : 0))); vp -= std::floor(vp); add_ = K.vib * n.vib * (.4 + pf) * on * std::sin(dsp::TAU * vp) * (1 - tn); }
        }
        if ((driftN -= dt) <= 0) { driftN = .1 + .25 * std::fabs(rnd()); driftT = rnd(); } drift += (driftT - drift) * (1 - std::exp(-dt / .15));
        shown = st + add_;
        return 440 * std::exp2((st + add_ + K.shift + (P ? P->cents : 0) / 100 + (.1 + .5 * pf) * .16 * drift - 69) / 12);
    }

    void sound(const Knobs& K, double f, float* o) {
        const int CT = K.ct; const vox::Person* own = P && P->own ? &P->who : nullptr; const double cm = dsp::clamp((own ? own->cm : K.cm) * (P ? P->longer : 1), 5, 40); if (!sect) size = cm; size += (cm - size) * .05;
        if (!sect) { light = P && P->role != LEAD; sect = light ? (size < 17.5 ? tract::NS / 2 : size > 35 ? tract::NS * 2 : tract::NS) : size < 10.5 ? tract::NS / 2 : size > 21 ? tract::NS * 2 : tract::NS;
            tube.begin(sect); half.reset(); std::memset(ring, 0, sizeof ring); w = 0; had = 0; for (int i = 0; i < sect; i++) { const double x = ((i + .5) / sect - .6) / .07; backW[i] = std::exp(-x * x); } }
        const auto& G = glottis::Tables::get(); const auto& FK = al::dsp::WideKernel::get(); const double rate = tract::rateOf(sect) * tract::kCm / size, r = rate / (light ? 1 : 2) / K.sr; const int n = std::max(0, (int)std::ceil(r * CT + 17 - had)), steps = light ? n : n * 2;
        if (n) {
            tract::Mouth m; m.front = at[0]; m.open = at[1]; m.lips = at[2]; m.tip = at[3]; m.nose = at[4]; double wd[tract::MAXS]; tract::widths(m, wd, sect);
            if (at[5] > 1e-4f) for (int i = 0; i < sect; i++) wd[i] = std::max(.045, wd[i] * (1 - at[5] * backW[i]));
            tube.shape(wd, at[4] < .001f ? 0 : at[4], K.walls, steps);
            const double i1 = std::min(.2, f / rate); if (inc == 0) inc = i1; const double di = (i1 - inc) / steps;
            const double loud = at[9], press = dsp::clamp((own ? own->press : K.press) + .35 * (loud - .75), 0, 1), rd = .45 + (1 - press) * 1.7, sh = dsp::clamp(std::log(rd / .3) / std::log(9.) * (glottis::SHAPES - 1), 0, glottis::SHAPES - 1.001); const int si = (int)sh; const float su = (float)(sh - si);
            int mip; G.pick(std::max(f, inc * rate), std::min(21000., rate * .45), mip);
            const float nz = (float)std::sqrt(rate / 90600) * (P ? P->noise : 1.f), a1 = (float)a0, da = (float)((loud - a0) / steps), br = (float)((own ? own->breath : K.breath) * .12), h1 = at[7] * (float)K.hiss, dh = (h1 - hiss) / (float)steps, air = at[8], voi = at[6] * (float)K.voice, rasp = (float)(own ? own->rasp : K.rasp), hu = (float)(.1 + .5 * K.human);
            const float lpC = (float)(1 - std::exp(-dsp::TAU * 9000 / rate)), hpC = (float)(1 - std::exp(-dsp::TAU * 500 / rate)), sib = at[3] > .79f && at[3] < .87f ? (float)std::pow(.93, 90600 / rate) : 0.f; float mb[2] = {0, 0};
            for (int i = 0; i < steps; i++) {
                inc += di; ph += inc * (1 + jit);
                if (ph >= 1) { ph -= 1; cyc++; jit = hu * .012 * rnd() + rasp * .05 * rnd(); am = 1 - hu * .08 * std::fabs(rnd()) - rasp * .25 * std::fabs(rnd()); ra = 1 - rasp * .6f * (float)(cyc & 1); }
                const float a = a1 + da * (float)i, op = G.open(si, su, ph), no = rnd(); lp += (no - lp) * lpC; hp += (lp - hp) * hpC; const float nn = lp - hp, nb = nn - sib * pn; pn = nn;
                const float in = a * (G.read(si, su, mip, ph) * (float)am * ra * voi + nn * (br * (.25f + .95f * op * voi) + air * .35f) * nz), hs = (hiss + dh * (float)i) * a * nb * nz * (1 - .5f * voi * op), z = tube.step(in, .95f - .16f * op * voi, hs);
                if (light) { w = (w + 1) & (RING - 1); ring[w] = z; } else { mb[i & 1] = z; if (i & 1) { w = (w + 1) & (RING - 1); ring[w] = (float)half.down(mb[0], mb[1]); } }
            }
            a0 = loud; hiss = h1; had += n;
        }
        for (int i = 0; i < CT; i++) { had -= r; o[i] = FK.read(ring, RING - 1, w, had); }
    }
};

// ---- the score: "vs" = [[beat, length, pitch, velocity, line, word, bits, sounds, slide in, vibrato, end bend or null, take, drawn pitch or null], ...]
// (bits 1: stressed, 2: an accent, 4: rapped; no sounds: the vowel before goes on), "vr" = [from, to, ...] the beats of the clips with words,
// "vox" = who sings it (model/vocals.h), "vk" = the song's chords for the harmonies
class Choir {
public:
    static constexpr int kMost = 12, kKeys = 4;
    std::vector<Part> parts; std::vector<double> range; std::vector<Note> words;   // words: the lead's syllables in order, for keys played by hand
    bool any() const { return !parts.empty(); }
    bool holds(double beat) const { for (size_t i = 0; i + 1 < range.size(); i += 2) if (beat >= range[i] - .02 && beat < range[i + 1] - 1e-3) return true; return false; }

    void read(const JValue& o, int singers) {
        parts.clear(); range.clear(); words.clear(); const JValue& vs = o["vs"]; if (vs.t != JValue::Array || vs.a.empty()) return;
        for (auto& x : o["vr"].a) range.push_back(x.num(0));
        // the notes of one moment share a syllable: the highest is the melody, the others sing along
        std::vector<vox::Sung> lane[4]; std::vector<const JValue*> all; for (auto& e : vs.a) if (e.a.size() >= 8) all.push_back(&e);
        std::stable_sort(all.begin(), all.end(), [](const JValue* a, const JValue* b) { return a->a[0].num(0) < b->a[0].num(0) - 1e-9; });
        for (size_t i = 0; i < all.size();) {
            size_t j = i; const double b0 = all[i]->a[0].num(0); while (j < all.size() && all[j]->a[0].num(0) < b0 + .02) j++;
            std::vector<const JValue*> g(all.begin() + (long)i, all.begin() + (long)j); std::stable_sort(g.begin(), g.end(), [](const JValue* a, const JValue* b) { return a->a[2].num(0) > b->a[2].num(0); });
            const JValue* word = nullptr; for (auto* e : g) if (!word && !e->a[7].str().empty()) word = e;
            for (size_t k = 0; k < g.size() && k < 4; k++) { lane[k].push_back(note(*g[k], word ? *word : *g[k])); lane[k].back().from = (int)(g[k] - &vs.a[0]); }
            i = j;
        }
        vox::Fits F; fits(o["vk"], F); const JValue& V = o["vox"]; const bool rap = !lane[0].empty() && lane[0][0].rap;
        auto put = [&](const std::vector<vox::Sung>& N, Role role, const JValue& c, uint32_t seed) -> Part& {
            parts.emplace_back(); Part& p = parts.back(); p.role = role; p.seed = seed; p.id = (int)c["id"].num(0); p.pan = (float)dsp::clamp(c["x"].num(0), -1, 1); p.dist = (float)dsp::clamp(c["y"].num(0), 0, 1);
            if (const vox::Person* w = vox::personOf(c["who"].str())) { p.own = true; p.who = *w; }
            if (role != LEAD) { p.loose = 1.7f; p.noise = .55f; p.cents = std::round(roll(seed, 3) * 8); p.dry = true; p.longer = p.own ? 1 : 1 + .025 * roll(seed, 4); }
            p.gain = (role == LEAD ? 1.f : .62f) * (float)dsp::clamp(c["vol"].num(100), 0, 200) / 100;
            notes(p, N, vs); return p;
        };
        const JValue nil; uint32_t id = 1; bool lead = false; const JValue& crew = V["crew"];
        if (crew.t == JValue::Array) for (auto& c : crew.a) {
            const std::string k = c["k"].str(); if (k == "lead") lead = true; if (truthy(c["off"]) || parts.size() >= kMost) continue; const uint32_t seed = (uint32_t)c["id"].num(id); id++;
            if (k == "lead") put(lane[0], LEAD, c, 1);
            else if (k == "dbl") { Part& p = put(lane[0], DOUBLE, c, seed + 1); if (rap) for (auto& n : p.n) n.m -= 1.5f; }
            else if (k == "up" || k == "dn") put(vox::harmony(lane[0], F, k == "up" ? 1 : -1), HARMONY, c, seed + 1);
            else if (k == "oct") { std::vector<vox::Sung> N = lane[0]; for (auto& n : N) n.m -= 12; put(N, HARMONY, c, seed + 1); }
            else if (k == "spot") put(vox::lineEnds(lane[0]), DOUBLE, c, seed + 1);
            else if (k == "adl") { put(vox::answers(lane[0], rap ? 3 : 0, 1e9), ANSWER, c, seed + 1); }
        }
        if (!lead) { put(lane[0], LEAD, nil, 1); std::rotate(parts.begin(), parts.end() - 1, parts.end()); }
        // no crew chosen yet: the knob Singers gives doubles left and right
        if (crew.t != JValue::Array) for (int i = 1; i < singers; i++) { Part& p = put(lane[0], DOUBLE, nil, (uint32_t)i + 1); p.pan = (i & 1 ? 1.f : -1.f) * (i > 2 ? .4f : .8f); p.gain = .4f; }
        for (int k = 1; k < 4; k++) if (!lane[k].empty() && parts.size() < kMost) { Part& p = put(lane[k], HARMONY, nil, 40u + (uint32_t)k); p.pan = k == 1 ? .3f : k == 2 ? -.3f : 0.f; }
        for (auto& p : parts) if (p.role == LEAD) { for (auto& n : p.n) if (n.sung) words.push_back(n); break; }
        parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Part& p) { return p.n.empty(); }), parts.end());
    }

    // a singer in the hand: "3.x" or "3.y" is where the one with this id stands (audio thread; the line glides there)
    void move(const char* at, double v) {
        char* end = nullptr; const long id = std::strtol(at, &end, 10); if (id <= 0 || end[0] != '.' || !end[1] || end[2]) return;
        for (auto& p : parts) if (p.id == id) { if (end[1] == 'x') p.pan = (float)dsp::clamp(v, -1, 1); else if (end[1] == 'y') p.dist = (float)dsp::clamp(v, 0, 1); }
    }

private:
    static bool truthy(const JValue& v) { return (v.t == JValue::Bool && v.b) || (v.t == JValue::Number && v.n != 0); }
    static vox::Sung note(const JValue& e, const JValue& word) {
        vox::Sung n; auto num = [](const JValue& a, size_t i, double d) { return i < a.a.size() && a.a[i].t == JValue::Number ? a.a[i].n : d; };
        n.b = num(e, 0, 0); n.l = num(e, 1, .25); n.m = num(e, 2, 60); n.line = (int)num(word, 4, 0); n.wi = (int)num(word, 5, 0); const int bits = (int)num(word, 6, 1); n.stress = bits & 1; n.acc = bits & 2; n.ph = word.a[7].str(); n.sung = !n.ph.empty();
        n.loud = .42 + .55 * num(e, 3, .8); if (n.sung && !n.stress) n.loud *= .9; n.scoop = num(e, 8, 1); n.vib = num(e, 9, 1); n.bends = e.a.size() > 10 && e.a[10].t == JValue::Number; n.bend = num(e, 10, 0); n.take = (int)num(e, 11, 0); n.rap = bits & 4; return n;
    }
    static void notes(Part& p, const std::vector<vox::Sung>& N, const JValue& vs) {
        for (size_t i = 0; i < N.size(); i++) {
            const vox::Sung& s = N[i]; Note n; n.b = s.b; n.e = s.b + std::max(1e-3, s.l); if (i + 1 < N.size()) n.e = std::max(n.b + 1e-3, std::min(n.e, N[i + 1].b)); n.m = (float)s.m; n.ph = Phones::of(s.ph); n.sung = s.sung; n.stress = s.stress; n.line = s.line; n.wi = s.wi; n.take = s.take;
            n.loud = (float)s.loud; n.scoop = n.askSc = (float)s.scoop; n.vib = n.askVb = (float)s.vib; n.bends = s.bends; n.bend = (float)s.bend;
            const JValue* e = s.from >= 0 ? &vs.a[(size_t)s.from] : nullptr; const int take = s.take; n.rap = s.rap; n.seed = dice((uint32_t)i * 131u + p.seed * 7919u + (uint32_t)take * 104729u);
            if (take > 0) { const float r = roll((uint32_t)take * 917u + p.seed, (uint32_t)(s.line * 7 + (int)i)); n.late = r * .016f * (n.rap ? 1.3f : 1.f); if (n.rap) n.m += r * 1.2f; n.scoop = std::min(4.f, std::max(0.f, n.scoop * (1 + r * .8f))); n.vib = std::min(3.f, std::max(0.f, n.vib * (1 + r * .5f))); }
            if (e && e->a.size() > 12 && e->a[12].t == JValue::Array) { n.ps = (int)p.pts.size(); for (auto& q : e->a[12].a) if (q.a.size() > 1) { p.pts.push_back({(float)q.a[0].num(0), (float)dsp::clamp(q.a[1].num(0), -48, 48), q.a.size() > 2 && q.a[2].num(0) != 0}); n.nps++; } }
            p.n.push_back(n); p.said.push_back(s.sung ? s.ph : std::string());
        }
    }
    static void fits(const JValue& k, vox::Fits& F) {
        if (k.t != JValue::Object) return;
        Params q; q.v = k; SongNotes s; s.read(q); F.scale = s.base; F.root = s.root; for (int i = 0; i < s.n; i++) F.at.push_back({s.b[i], s.m[i] ? s.m[i] : s.base, s.ch[i] ? s.ch[i] : (uint16_t)0});
    }
};

// ---- the finished lines. Nothing here gets memory: it runs on the audio thread
class Ready {
public:
    Ready() = default; Ready(const Ready&) = delete; Ready& operator=(const Ready&) = delete;
    ~Ready() { for (Play& p : play) drop(p); shelf::Shelf::give(S); }
    // another set, also in the middle of a line: what sounds goes on, to its end, and only then its part sings from the new set
    void take(uint64_t id) {
        if (S ? S->id == id : !id) return;
        const shelf::Set* n = shelf::Shelf::get().take(id);
        if (n) for (Play& p : play) if (p.on) for (auto& q : n->lines) if (q.wav == p.l->wav && q.part == p.l->part && std::fabs(q.at - p.l->at) < 1e-3) { shelf::Shelf::hold(n); shelf::Shelf::give(p.s); p.s = n; p.l = &q; break; }
        shelf::Shelf::give(S); S = n;
    }
    void stop() { for (Play& p : play) p.to = 0; }
    bool idle() const { for (const Play& p : play) if (p.on) return false; return true; }
    bool idle(int part) const { for (const Play& p : play) if (p.on && p.l->part == part) return false; return true; }
    // is there a line from the beat b on, within `far` beats
    bool due(double b, double far) const { if (S) for (auto& l : S->lines) if (l.at < b + far && l.end(rate(*S, l)) > b) return true; return false; }

    // one piece of one part, added to o, where the song is at the beat b
    void piece(int part, double b, double bps, double sr, int CT, bool rolling, float* o) {
        const auto& FK = al::dsp::WideKernel::get(); const double step = shelf::kRate / sr; if (idle(part) && !(rolling && S)) return;
        for (Play& p : play) if (p.on && p.l->part == part && (!rolling || std::fabs(p.at - (b - p.l->at) / bps * shelf::kRate) >= 48)) p.to = 0;   // 2 ms off: the song jumped
        if (rolling && S) for (auto& l : S->lines) {
            if (l.part != part || !fits(*S, l, bps)) continue;
            if (b < l.at) break;
            const double at = (b - l.at) / bps * shelf::kRate; if (at >= (double)l.wav->size()) continue;
            Play* free = nullptr; bool has = false;
            for (Play& p : play) { if (p.on && p.to > 0 && p.l->part == part && (p.l == &l || (p.s != S && l.at < p.l->end(bps)))) has = true; if (!p.on) free = &p; }   // its last version sings to the end
            if (!has && free) { *free = Play(); free->on = true; free->s = S; shelf::Shelf::hold(S); free->l = &l; free->at = at; free->to = 1; free->g = at < 24 ? 1.f : 0.f; }
        }
        for (Play& p : play) if (p.on && p.l->part == part) {
            const std::vector<float>& w = *p.l->wav; const float d = (float)(1 / (.02 * sr)); float lv = loud(*p.l, p.at / shelf::kRate); const float lv1 = loud(*p.l, (p.at + step * CT) / shelf::kRate), dl = (lv1 - lv) / (float)CT;
            for (int i = 0; i < CT; i++) {
                p.g = p.to > p.g ? std::min(p.to, p.g + d) : std::max(p.to, p.g - d); lv += dl;
                float x[32]; const long k = (long)p.at - 15; const double f = p.at - std::floor(p.at);
                if (k >= 0 && k + 32 <= (long)w.size()) std::memcpy(x, &w[(size_t)k], sizeof x); else for (int j = 0; j < 32; j++) x[j] = k + j >= 0 && k + j < (long)w.size() ? w[(size_t)(k + j)] : 0;
                o[i] += FK.read(x, 31, 31, 16 - f) * p.g * lv; p.at += step;
            }
            if (p.at > (double)w.size() + 16 || (p.to == 0 && p.g <= 0)) drop(p);
        }
    }

private:
    struct Play { bool on = false; const shelf::Set* s = nullptr; const shelf::Line* l = nullptr; double at = 0; float g = 0, to = 0; };   // s: held while it sounds
    const shelf::Set* S = nullptr; Play play[32];
    static void drop(Play& p) { if (p.on) shelf::Shelf::give(p.s); p = Play(); }
    static double rate(const shelf::Set& s, const shelf::Line& l) { return l.bps > 0 ? l.bps : s.bps; }
    static bool fits(const shelf::Set& s, const shelf::Line& l, double bps) { return std::fabs(bps / rate(s, l) - 1) < .06; }   // sung at about this tempo: it begins on its beat, and the new take is on its way
    static float loud(const shelf::Line& l, double t) {
        const auto& G = l.gain; if (G.empty()) return 1; if (t <= G[0].first) return G[0].second;
        for (size_t i = 1; i < G.size(); i++) if (t < G[i].first) return G[i - 1].second + (G[i].second - G[i - 1].second) * (float)((t - G[i - 1].first) / std::max(1e-6f, G[i].first - G[i - 1].first));
        return G.back().second;
    }
};

}  // namespace sung
}  // namespace inst
}  // namespace al
