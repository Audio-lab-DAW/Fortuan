// SPDX-License-Identifier: GPL-3.0-or-later
// Ceremony, the part of Gaia that ritual music asks for (31 Dec 2026, Ilja's picks): a place to stand in, a held drone, bells
// and bowls on the bars you choose, rounds that are counted, voices and a frame drum. The instrument (instruments/gaia.cpp) and
// the effect (dev_gaia.h) hold one each. Everything is worked out, nothing is recorded, and no words are sung.
//   Place   cathedral, temple, cave: the reverb ring (dsp/al_ring.h) with long, middle and dark losses. Desert: no walls, only a
//           few late answers from rocks far away, without their top.
//   Drone   tanpura: four strings plucked in turn, the overtones handed down one by one as the thread under the string does.
//           Ison: low voices that hold one note. Organ: a pedal note.
//   Time    all of it follows the song's beat, looked at every 32 samples counted from the device's own start: an export is
//           what was heard, for every block size. It sounds only while the song plays.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include "../../dsp/al_ring.h"
#include "key_tuning.h"

namespace al {
namespace ceremony {

enum Place { NoPlace, Cathedral, Temple, Cave, Desert };
enum Drone { NoDrone, Tanpura, Ison, Organ };
enum Bell { NoBell, Church, Bowl, Gong, Hand };
enum Drum { NoDrum, Heart, Walk, Six, Trance };

struct Settings {
    bool on = false;
    int place = Cathedral, drone = NoDrone, bell = NoBell, drum = NoDrum, count = 0, unit = 1, note = -1;   // note: 0..11, -1 the song's key
    double placeAmt = .45, placeSize = 1, droneLev = .5, droneOct = 0, bellLev = .5, bellBars = 4, countLev = .5, bead = .2, drumLev = .5, voices = 0;
    int songRoot = -1;
    // one setting by its name; false: none of these
    bool text(const std::string& k, const std::string& v) {
        const auto pick = [&](std::initializer_list<const char*> l) { int i = 0; for (const char* c : l) { if (v == c) return i; i++; } return 0; };
        if (k == "cere") on = v == "on";
        else if (k == "sacred") place = pick({"off", "cathedral", "temple", "cave", "desert"});
        else if (k == "drone") drone = pick({"off", "tanpura", "ison", "organ"});
        else if (k == "dnote") note = v.empty() || v[0] < '0' || v[0] > '9' ? -1 : std::min(11, std::atoi(v.c_str()));
        else if (k == "bell") bell = pick({"off", "church", "bowl", "gong", "hand"});
        else if (k == "count") count = std::max(0, std::min(108, std::atoi(v.c_str())));
        else if (k == "cunit") unit = v == "4" ? 4 : 1;
        else if (k == "drum") drum = pick({"off", "heart", "walk", "six", "trance"});
        else return false;
        return true;
    }
    int root() const { return note >= 0 ? note : songRoot >= 0 ? songRoot : 0; }   // no key in the song: C
};
constexpr const char* kTexts[] = {"cere", "sacred", "drone", "dnote", "bell", "count", "cunit", "drum"};

// where the count stands at a beat: 1 .. n, and how many rounds are done
struct Round { int at, done; };
inline Round roundAt(double beat, int n, int unit) {
    const long k = (long)std::floor(std::max(0.0, beat) / std::max(1, unit) + 1e-6);
    return n > 0 ? Round{(int)(k % n) + 1, (int)(k / n)} : Round{0, 0};
}

inline ring::Set room(int place, double size) {
    ring::Set s; s.lines = 32; s.air = 1;
    if (place == Temple) { s.tMin = .011; s.tMax = .046; s.dif = .009; s.seed = 5; s.rt[0] = 2.8; s.rt[1] = 2.4; s.rt[2] = 1.3; }
    else if (place == Cave) { s.tMin = .017; s.tMax = .125; s.dif = .004; s.seed = 11; s.rt[0] = 5.2; s.rt[1] = 3.1; s.rt[2] = .8; s.f1 = 220; s.f2 = 1800; }
    else { s.tMin = .032; s.tMax = .118; s.dif = .024; s.seed = 3; s.rt[0] = 7.6; s.rt[1] = 6.4; s.rt[2] = 2.4; s.f1 = 300; }
    for (double& t : s.rt) t *= size;
    return s;
}

class Ceremony {
public:
    static constexpr int CT = 32;
    Settings set;

    void prepare(double sr) {
        sr_ = sr; ring_.prepare(sr, .13, .03, 0); gap_.assign((size_t)(1.1 * sr) + 8, 0.f); kc_ = 1 - std::exp(-1 / (.012 * sr)); reset();
    }
    void reset() {
        ring_.rest(); std::fill(gap_.begin(), gap_.end(), 0.f); at_ = 0; pos_ = CT; was_ = -1; rolled_ = false; place_ = -1; size_ = 0; amt_ = 0; now_ = NoPlace; tail_ = 0; far_[0] = far_[1] = 0; hp_ = 0;
        for (Part& q : drone_) q = Part(); for (Part& q : choir_) q = Part(); for (Hit& h : hits_) h = Hit();
        phases(); droneG_ = choirG_ = 0; t_ = 0; next_ = 0; rnd_ = 0x2545f491u; pluck_[0] = pluck_[1] = pluck_[2] = pluck_[3] = 1e9;
    }
    // something of it still sounds: the host must go on calling
    bool sounding() const { return tail_ > 0; }

    // adds to L and R, up to any number of frames. beat: the song's at the first one, bpf: beats a frame lasts
    void process(float* L, float* R, int n, double beat, double bpf, bool rolling, const KeyTuning& tun) {
        for (int i = 0; i < n;) {
            if (pos_ >= CT) tick(beat + i * bpf, bpf, rolling, tun);
            const int m = std::min(n - i, CT - pos_);
            float il[CT], ir[CT], wl[CT], wr[CT];
            for (int k = 0; k < m; k++) { L[i + k] += oL_[pos_ + k]; R[i + k] += oR_[pos_ + k]; il[k] = L[i + k]; ir[k] = R[i + k]; }
            const bool want = set.on && set.place != NoPlace && set.placeAmt > 0;
            if (now_ == NoPlace && want) { now_ = set.place; at_ = 0; if (now_ == Desert) std::fill(gap_.begin(), gap_.end(), 0.f); else ring_.rest(); far_[0] = far_[1] = 0; }
            if (now_ != NoPlace) {
                float in[CT];
                // another place: what rings fades out, then the new one begins
                const double to = want && set.place == now_ ? set.placeAmt : 0;
                float heard = 0;
                if (now_ == Desert) {
                    const int N = (int)gap_.size();
                    static constexpr double kAt[4] = {.31, .47, .72, 1.03}; static constexpr float kHow[4] = {.54f, .42f, .24f, .15f};
                    int d[4]; for (int e = 0; e < 4; e++) d[e] = std::min(N - 1, (int)(kAt[e] * std::sqrt(size_) * sr_));
                    const float lp = (float)(1 - std::exp(-6.283185307 * 1500 / sr_));
                    for (int k = 0; k < m; k++) {
                        gap_[(size_t)at_] = .5f * (il[k] + ir[k]);
                        const auto tap = [&](int e) { int j = at_ - d[e]; if (j < 0) j += N; return kHow[e] * gap_[(size_t)j]; };
                        far_[0] += (tap(0) + .4f * tap(1) + tap(2) + .5f * tap(3) - far_[0]) * lp; far_[1] += (.4f * tap(0) + tap(1) + .4f * tap(2) + tap(3) - far_[1]) * lp;
                        wl[k] = far_[0]; wr[k] = far_[1]; if (++at_ >= N) at_ = 0;
                    }
                } else {
                    if (place_ != now_ || size_ != set.placeSize) { place_ = now_; size_ = set.placeSize; const ring::Set s = room(now_, size_); ring_.set(s); ringG_ = .62 / std::sqrt(std::max(1e-9, ring_.planOf(s).energy(s, sr_, 1))) * (now_ == Cathedral ? 1. : now_ == Cave ? 1.1 : 1.2); }
                    const float lo = (float)(1 - std::exp(-6.283185307 * 90 / sr_));
                    for (int k = 0; k < m; k++) { const float x = .5f * (il[k] + ir[k]); hp_ += (x - hp_) * lo; in[k] = x - hp_; }   // rumble stays out of the stone
                    ring_.process(in, in, wl, wr, m);
                    for (int k = 0; k < m; k++) { wl[k] *= (float)ringG_; wr[k] *= (float)ringG_; }
                }
                if (now_ == Desert) size_ = set.placeSize;
                for (int k = 0; k < m; k++) { amt_ += (to - amt_) * kc_; const float a = (float)amt_; L[i + k] += a * wl[k]; R[i + k] += a * wr[k]; heard = std::max(heard, std::fabs(a * wl[k]) + std::fabs(a * wr[k])); }
                if (heard > 1e-6f) tail_ = (long)(2 * sr_);
                if (to == 0 && amt_ < 1e-5) { now_ = NoPlace; amt_ = 0; place_ = -1; }
            }
            if (tail_ > 0) tail_ -= m;
            pos_ += m; i += m;
        }
    }

private:
    struct Part { float x = 1, y = 0, c = 1, s = 0, amp = 0; };
    struct Hit { int kind = 0; double t = 1e9, f = 0, lev = 0; Part p[10]; float noise = 0; };
    struct Tone { int n; double r[10], a[10], d[10]; };   // ratios, loudness, seconds to fall 60 dB
    enum Kind { kNone, kChurch, kBowl, kGong, kHand, kSoft, kBead, kLow, kRim };

    static const Tone& toneOf(int k) {
        static const Tone T[] = {
            {0, {}, {}, {}},
            {9, {.5, 1, 1.19, 1.5, 2, 2.51, 2.66, 3.01, 4.1}, {.55, .7, .62, .3, .8, .3, .24, .3, .2}, {16, 9, 7, 5, 4.5, 2.6, 2.2, 1.8, 1.1}},                     // church: hum, prime, minor third, fifth, octave
            {8, {1, 1.004, 2.76, 2.772, 5.4, 5.42, 8.93, 8.97}, {.6, .5, .34, .28, .14, .11, .05, .04}, {18, 17, 11, 10, 6, 5.5, 3, 2.8}},                          // bowl: each mode as two that beat
            {10, {1, 1.48, 1.93, 2.31, 2.84, 3.37, 4.06, 4.71, 5.63, 6.9}, {.6, .5, .55, .5, .45, .42, .36, .3, .24, .16}, {14, 12, 11, 9, 8, 7, 6, 5, 4, 3}},     // gong: swells before it dies
            {6, {1, 1.006, 2.74, 2.752, 5.2, 5.22}, {.6, .55, .3, .26, .1, .08}, {5, 4.8, 2.6, 2.4, 1.1, 1}},                                                       // two small cymbals
            {4, {1, 1.003, 2.76, 5.4}, {.6, .5, .22, .06}, {7, 6.5, 3, 1.2}},                                                                                       // the soft bell after a round
            {3, {1, 2.3, 4.1}, {.6, .35, .2}, {.05, .035, .02}},                                                                                                    // a bead of wood
            {5, {1, 1.593, 2.136, 2.296, 2.653}, {1, .5, .3, .25, .18}, {.75, .42, .3, .25, .2}},                                                                   // the skin of a frame drum, struck low
            {5, {1.593, 2.136, 2.653, 3.5, 4.06}, {.35, .5, .5, .4, .3}, {.22, .2, .16, .12, .1}}};                                                                 // and near its rim
        return T[k];
    }
    static double hz(double m) { return 440 * std::exp2((m - 69) / 12); }
    void phases() {
        int i = 0; for (Part& q : drone_) { const double a = 2.399963 * i++; q.x = (float)std::cos(a); q.y = (float)std::sin(a); }
        for (Part& q : choir_) { const double a = 2.399963 * i++; q.x = (float)std::cos(a); q.y = (float)std::sin(a); }
    }
    double chance() { rnd_ ^= rnd_ << 13; rnd_ ^= rnd_ >> 17; rnd_ ^= rnd_ << 5; return (double)(rnd_ >> 8) / 16777216.0; }

    void strike(int kind, double f, double lev) {
        Hit* h = &hits_[0]; for (Hit& q : hits_) if (q.t > h->t) h = &q;   // the oldest
        h->kind = kind; h->t = 0; h->f = f; h->lev = lev; h->noise = kind == kRim ? .5f : kind == kLow ? .16f : kind == kBead ? .1f : 0;
        if (tail_ < (long)sr_) tail_ = (long)sr_;
    }
    // one partial for 32 samples: from the loudness it had to `to`
    void run(Part& q, double f, double to, double side) {
        if (f > .45 * sr_) to = 0;
        if (q.amp == 0 && to == 0) return;
        const double w = 6.283185307179586 * std::min(f, .45 * sr_) / sr_; q.c = (float)std::cos(w); q.s = (float)std::sin(w);
        const float r = q.x * q.x + q.y * q.y, fix = 1.5f - .5f * r; float x = q.x * fix, y = q.y * fix, a = q.amp;
        if (to < 1e-7) to = 0;
        const float da = ((float)to - a) / CT, gl = (float)(1 - side), gr = (float)(1 + side), c = q.c, s = q.s;
        for (int k = 0; k < CT; k++) { const float nx = x * c - y * s; y = x * s + y * c; x = nx; a += da; const float o = a * y; oL_[k] += o * gl; oR_[k] += o * gr; }
        q.x = x; q.y = y; q.amp = (float)to;
    }
    // how much of a partial at f a throat lets through, singing between "oh" (0) and "ah" (1)
    static double throat(double f, double v) {
        const double F[3] = {420 + 280 * v, 820 + 330 * v, 2500}, A[3] = {1, .5 + .1 * v, .12}, B[3] = {90, 110, 220};
        double o = .01; for (int i = 0; i < 3; i++) { const double d = (f - F[i]) / B[i]; o += A[i] / (1 + d * d); }
        return o;
    }

    void tick(double beat, double bpf, bool rolling, const KeyTuning& tun) {
        pos_ = 0; std::memset(oL_, 0, sizeof oL_); std::memset(oR_, 0, sizeof oR_);
        const bool go = set.on && rolling; const double dt = CT / sr_, step = CT * bpf;
        // the beats this piece begins with: `every` beats; true on the first piece at or after one
        const bool fresh = !rolled_ || beat < was_ - 1e-9 || beat > was_ + 4 * step + 1e-9;
        const auto on = [&](double every, double off = 0) {
            const double a = std::floor((beat - off) / every + 1e-7);
            if (fresh) return (beat - off) - a * every < 1.01 * step && beat - off > -1e-7;
            return a > std::floor((was_ - off) / every + 1e-7) && beat - off > -1e-7;
        };
        const auto key = [&](int k) { return hz(tun.at(k)); };
        const int root = set.root();
        const bool idle = !go && droneG_ == 0 && choirG_ == 0 && tail_ <= 0;
        if (idle) { rolled_ = false; was_ = beat; return; }
        t_ += dt;

        if (go) {
            if (set.bell != NoBell && on(4 * std::max(1.0, std::round(set.bellBars)))) {
                const int k = set.bell == Church ? 60 : set.bell == Bowl ? 48 : set.bell == Gong ? 36 : 84;
                strike(set.bell == Church ? kChurch : set.bell == Bowl ? kBowl : set.bell == Gong ? kGong : kHand, key(k + root), set.bellLev);
            }
            if (set.count > 0 && on(set.unit)) {
                const Round r = roundAt(beat, set.count, set.unit);
                if (r.at == 1 && r.done > 0) strike(kSoft, key(72 + root), set.countLev);
                else if (set.bead > 0) strike(kBead, 1650 + 120 * chance(), set.bead * set.countLev * 1.4);
            }
            if (set.drum != NoDrum) {
                static constexpr const char* kPat[] = {"", "o.u.....o.u.....", "o.......u...x...", "o..x.uo..x.x", "o.x.u.x.o.xxu.x."};
                const char* pat = kPat[set.drum]; const int len = (int)std::strlen(pat); const double every = 4.0 / len;
                if (on(every)) {
                    const char c = pat[(int)(((long)std::floor(beat / every + 1e-6)) % len)];
                    if (c == 'o') strike(kLow, 78, set.drumLev); else if (c == 'u') strike(kLow, 82, set.drumLev * .5); else if (c == 'x') strike(kRim, 92, set.drumLev * (.45 + .15 * chance()));
                }
            }
        }

        // ---- the drone
        const bool dOn = go && set.drone != NoDrone;
        if (dOn) kind_ = set.drone;
        droneG_ += ((dOn && kind_ == set.drone ? set.droneLev : 0) - droneG_) * (1 - std::exp(-dt / .35)); if (!dOn && droneG_ < 1e-4) droneG_ = 0;
        const int base = 36 + root + 12 * (int)std::lround(set.droneOct);
        if (droneG_ > 0) {
            if (kind_ == Tanpura) {
                // the low fifth, twice the octave, the root: one string every two beats
                static constexpr int kStr[4] = {7, 12, 12, 0};
                if (go) for (int s = 0; s < 4; s++) if (on(8, 2 * s)) pluck_[s] = 0; else if (fresh) pluck_[s] = std::fmod(beat - 2 * s + 800, 8) / std::max(1e-9, bpf * sr_);
                for (int s = 0; s < 4; s++) {
                    pluck_[s] += dt; const double t = pluck_[s], f = key(base + kStr[s]) * (s == 2 ? 1.0009 : 1), up = std::min(1.0, t / .012), sweep = 15 * std::exp(-t / 1.1) + 2.2;
                    for (int i = 0; i < 18; i++) {
                        const double k = i + 1, d = (k - sweep) / 2.6, buzz = std::exp(-.5 * d * d);
                        run(drone_[s * 18 + i], f * k * (1 + .00004 * k * k), droneG_ * .075 * up * std::exp(-t * (.42 + .045 * k)) * (1 / k + .55 * buzz) * (i ? 1 : 1.2), (s - 1.5) * .3);
                    }
                }
            } else for (int v = 0; v < 3; v++) for (int i = 0; i < 24; i++) {
                const double k = i + 1; double f, a;
                if (kind_ == Ison) { f = key(base + 12) * k * (1 + (v - 1) * .0021 + .0016 * std::sin(t_ * (.7 + .23 * v) + v)); a = throat(f, .25 + .2 * std::sin(t_ * .21 + v)) / std::pow(k, .55) * .062; }
                else { static constexpr double kStop[3] = {1, 2, 3}; f = key(base) * k * kStop[v] * (1 + .0006 * (v - 1)); a = i < 10 ? .06 / (std::pow(k, 1.35) * (v + 1)) : 0; }
                run(drone_[v * 24 + i], f, droneG_ * a, (v - 1) * .45);
            }
        } else for (Part& q : drone_) if (q.amp != 0) run(q, 100, 0, 0);

        // ---- the voices: root, fifth and octave, breathing over eight beats
        const double swell = .55 + .45 * std::sin(6.283185307 * (beat / 8 - .25));
        choirG_ += ((go ? set.voices * swell : 0) - choirG_) * (1 - std::exp(-dt / .3)); if ((!go || set.voices <= 0) && choirG_ < 1e-4) choirG_ = 0;
        if (choirG_ > 0) {
            static constexpr int kN[6] = {0, 7, 12, 0, 7, 12};
            for (int v = 0; v < 6; v++) { const double f0 = key(48 + root + kN[v]) * (1 + (v < 3 ? -.0019 : .0019) + .0028 * std::sin(t_ * (4.9 + .17 * v) + 2 * v) * .6), open = .5 + .4 * std::sin(t_ * .33 + v);
                for (int i = 0; i < 14; i++) { const double k = i + 1, f = f0 * k; run(choir_[v * 14 + i], f, choirG_ * .05 * throat(f, open) / std::pow(k, .6), (v - 2.5) * .28); } }
        } else for (Part& q : choir_) if (q.amp != 0) run(q, 100, 0, 0);

        // ---- what was struck
        for (Hit& h : hits_) {
            if (!h.kind) continue;
            const Tone& T = toneOf(h.kind); double loud = 0; const double up = h.kind == kGong ? 1 : std::min(1.0, (h.t + dt) / .0015);
            for (int i = 0; i < 10; i++) {
                double a = 0, f = 100;
                if (i < T.n) {
                    f = h.f * T.r[i]; if (h.kind == kLow) f *= 1 + .16 * std::exp(-h.t / .035);
                    a = h.lev * T.a[i] * std::exp(-6.9 * h.t / T.d[i]) * up * (h.kind == kBead ? .16 : h.kind >= kLow ? .3 : .1);
                    if (h.kind == kGong) a *= 1 - std::exp(-(h.t + dt) / (.02 + .09 * i));   // the upper ones come later
                }
                run(h.p[i], f, a, h.kind == kBead ? .3 : h.kind >= kLow ? 0 : (i & 1 ? .35 : -.35)); loud = std::max(loud, a);
            }
            if (h.noise > 0) {   // the hand on the skin
                const float g0 = h.noise * (float)(h.lev * .22 * std::exp(-h.t / .012)), g1 = h.noise * (float)(h.lev * .22 * std::exp(-(h.t + dt) / .012));
                for (int k = 0; k < CT; k++) { const float g = g0 + (g1 - g0) * k / CT, x = (float)(2 * chance() - 1); skin_ += (x - skin_) * .35f; oL_[k] += skin_ * g; oR_[k] += skin_ * g; }
                if (g1 < 1e-5f) h.noise = 0;
            }
            h.t += dt; if (loud < 2e-6 && h.t > .05) { h.kind = kNone; h.t = 1e9; }
            else tail_ = std::max(tail_, (long)CT * 2);
        }
        if (droneG_ > 0 || choirG_ > 0) tail_ = std::max(tail_, (long)CT * 2);
        was_ = beat; rolled_ = go;
    }

    double sr_ = 48000, kc_ = .01, t_ = 0, was_ = -1, droneG_ = 0, choirG_ = 0, amt_ = 0, size_ = 0, ringG_ = 0, pluck_[4] = {1e9, 1e9, 1e9, 1e9};
    int pos_ = CT, at_ = 0, next_ = 0, place_ = -1, now_ = NoPlace, kind_ = NoDrone; bool rolled_ = false; long tail_ = 0; uint32_t rnd_ = 1;
    Part drone_[72], choir_[84]; Hit hits_[8]; float skin_ = 0, hp_ = 0, far_[2] = {}, oL_[CT] = {}, oR_[CT] = {};
    std::vector<float> gap_; ring::Ring ring_;
};

}  // namespace ceremony
}  // namespace al
