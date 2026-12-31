// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A changeable copy of an instrument (preset "pcopy", in a song "pcopy~<its dials>"): it plays recordings of a plug-in or of a
// heavy instrument, and up to eight of its dials still turn (docs/native-ui/changeable-copies.md; the app records it in
// native/app/copies/). Settings, "cp":
//   held, rel   seconds a recorded note is held, and how long it is measured after
//   roots       the recorded notes
//   d           the dials: [{k, lo, hi, log, def}], keys and numbers as the instrument it was made of has them
//   vel         1: the runs also say how hard the key was hit (0..1), after the dials' places
//   nv          own versions of the sound beside the first (0..4), after that: a run made with version i has 1 in place i
//   runs        [{x: [place, 0..1 each], g: what its file has to be multiplied with, lp: [from, to, ...] seconds per note, file}]
//   map file    the measured levels of every run and note (pcopy_map.h), given with setSample
// A voice reads the recorded run whose levels are nearest to what the dials ask for and bends its bands to them (frames of 1024,
// a quarter apart, read ahead, so nothing comes late). On a recorded place nothing is bent. A held sound goes round in its loop;
// letting go is measured too and laid over the held sound, so it can end at any time.
// Its own dials work on what comes out: Filter, Attack, Release, Drive, Space.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#include "../dsp/al_dsp.h"
#include "instrument.h"
#include "pcopy_map.h"

namespace al {
namespace inst {

using namespace pcopy;

class PlugCopy : public Instrument {
    using Chan = std::shared_ptr<const std::vector<float>>;
    static constexpr int kVoices = 16, kDials = 8, kVersions = 4, kAxes = kDials + 1 + kVersions, kMaxRuns = 160;
public:
    PlugCopy() : fft_(kFft) { own(); }
    const std::vector<ParamInfo>& params() const override { return params_; }

    void setJson(const JValue& o) override {
        const JValue& c = o["cp"];
        own();
        dials_.clear(); runs_.clear(); roots_.clear(); mapAt_ = nullptr; map_.reset();
        held_ = std::max(.2, c["held"].num(2.5)); rel_ = std::max(.1, c["rel"].num(1.5));
        if (c["d"].t == JValue::Array)
            for (const JValue& d : c["d"].a) {
                if ((int)dials_.size() >= kDials) break;
                Dial q; q.k = d["k"].str(); q.lo = d["lo"].num(0); q.hi = d["hi"].num(1); q.log = d["log"].t == JValue::Bool && d["log"].b && q.lo > 0;
                if (q.k.empty() || !(q.hi > q.lo)) continue;
                params_.push_back({q.k, q.k, "", q.lo, q.hi, d["def"].num(q.lo)});
                dials_.push_back(q);
            }
        vel_ = c["vel"].num(0) > 0; nv_ = std::max(0, std::min(kVersions, (int)c["nv"].num(0)));
        ax_ = (int)dials_.size() + (vel_ ? 1 : 0) + nv_;
        if (c["roots"].t == JValue::Array) for (const JValue& r : c["roots"].a) if (roots_.size() < 128) roots_.push_back((int)r.num(60));
        std::vector<double> places;
        if (c["runs"].t == JValue::Array)
            for (const JValue& r : c["runs"].a) {
                if ((int)runs_.size() >= kMaxRuns) break;
                Run u; u.gain = r["g"].num(1);
                for (int i = 0; i < std::max(1, ax_); i++) places.push_back(i < (int)r["x"].a.size() ? r["x"].a[(size_t)i].num(0) : 0);
                for (const JValue& t : r["lp"].a) u.loops.push_back(t.num(0));
                u.loops.resize(roots_.size() * 2, 0.0);
                runs_.push_back(std::move(u));
            }
        weights_.init(places, ax_, nv_);
        Instrument::setJson(o);
    }
    void setZoneSample(size_t i, Chan L, Chan R) override {
        if (i >= runs_.size() || !L || L->empty()) return;
        runs_[i].L = L; runs_[i].R = R && R->size() == L->size() ? R : L;
    }
    void setSample(Chan L, Chan R) override {   // the map; it comes as numbers, not at the engine's rate
        (void)R;
        if (L && L->size() >= runs_.size() * roots_.size() * kCell && !roots_.empty()) { map_ = L; mapAt_ = L->data(); }
    }

protected:
    void reset() override {
        for (V& v : v_) v.on = false;
        fl_.reset(); fr_.reset(); std::fill(space_.begin(), space_.end(), 0.f); spaceAt_ = 0; spaceOn_ = 0; damp_ = {};
        for (int i = 0; i < 4; i++) { static const double ms[4] = {29.7, 37.1, 41.9, 53.3}; tap_[i] = std::min<int>(kSpace - 1, (int)(ms[i] * .001 * sr_)); }
        age_ = 0; settle();
    }
    void settle() override {
        for (int i = 0; i < kAxes; i++) now_[(size_t)i] = goal(i);
        cut_ = p("cpcut"); drive_ = p("cpdrv"); mix_ = p("cpspc") / 100; ++moved_;
    }
    void onNoteOn(int pitch, double vel) override {
        if (runs_.empty() || roots_.empty() || !mapAt_) return;
        if (p("cpmono") >= .5) for (V& v : v_) if (v.on && !v.fade) v.fade = v.fadeN = std::max(1, (int)(.006 * sr_));
        V* s = nullptr;
        for (V& v : v_) if (!v.on) { s = &v; break; }
        if (!s) { for (V& v : v_) if (!s || (v.fade > 0) > (s->fade > 0) || ((v.fade > 0) == (s->fade > 0) && v.born < s->born)) s = &v; }
        V& v = *s;
        v.on = true; v.born = ++age_; v.pitch = pitch; v.vel = vel; v.down = true; v.fade = 0; v.t = 0; v.off = -1; v.hop = 0;
        v.root = 0;
        for (size_t i = 1; i < roots_.size(); i++) if (std::abs(roots_[i] - pitch) < std::abs(roots_[(size_t)v.root] - pitch)) v.root = (int)i;
        v.ratio = std::exp2((tuned(pitch) - roots_[(size_t)v.root]) / 12.0);
        for (int k = 0; k <= kFft / 2; k++) { const double b = bandOf(k * sr_ / kFft / v.ratio); v.bin[(size_t)k] = (unsigned char)std::min(kBands - 2, (int)b); v.part[(size_t)k] = (float)(b - v.bin[(size_t)k]); }
        v.pos = 0; v.rounds = 0; v.run = -1; v.was = -1; v.x = 1; v.seen = 0; v.first = true;
        v.hL.fill(0); v.hR.fill(0); v.oL.fill(0); v.oR.fill(0);
        aim(v, 0); 
        for (int i = 0; i < 4; i++) frame(v);
        v.hop = 0;
    }
    void onNoteOff(int pitch) override { for (V& v : v_) if (v.on && v.down && v.pitch == pitch) { v.down = false; v.off = v.t; } }
    void onAllOff() override { for (V& v : v_) if (v.on) { v.down = false; if (!v.fade) v.fade = v.fadeN = std::max(1, (int)(.005 * sr_)); } }

    void renderSpan(float* L, float* R, int n) override {
        const double soft = 1 - std::exp(-1 / (.01 * sr_));
        const double cutT = p("cpcut"), drvT = p("cpdrv"), mixT = p("cpspc") / 100, atk = p("cpatk") * sr_;
        for (int i = 0; i < n; i++) {
            if ((clock_++ & 63) == 0) glide();
            bendNow_ = pitchMod(sr_);
            double l = 0, r = 0;
            for (V& v : v_) {
                if (!v.on) continue;
                if (v.hop == kHop) { v.hop = 0; frame(v); if (!v.on) continue; }
                double y = v.vol();
                if (atk > 1 && v.t < atk) y *= v.t / atk;
                if (v.fade) { y *= (double)v.fade / v.fadeN; if (--v.fade == 0) { v.on = false; continue; } }
                l += v.oL[(size_t)v.hop] * y; r += v.oR[(size_t)v.hop] * y;
                v.hop++; v.t += 1;
            }
            cut_ += (cutT - cut_) * soft; drive_ += (drvT - drive_) * soft; mix_ += (mixT - mix_) * soft;
            if (cut_ < 19500) {
                if ((clock_ & 15) == 0 || cut_ != cutSet_) { if ((clock_ & 15) == 0 || cutSet_ == 0) { fl_.set(cut_, .707, sr_); fr_.g = fl_.g; fr_.k = fl_.k; fr_.a1 = fl_.a1; fr_.a2 = fl_.a2; fr_.a3 = fl_.a3; cutSet_ = cut_; } }
                l = fl_.tick(l); r = fr_.tick(r);
            } else { fl_.reset(); fr_.reset(); cutSet_ = 0; }
            if (drive_ > .01) {   // as loud as before for a sound of about -12 dB
                const double g = std::pow(10, drive_ / 100 * 30 / 20), back = .25 / std::tanh(.25 * g);
                l = std::tanh(l * g) * back; r = std::tanh(r * g) * back;
            }
            if (mix_ > .0005) spaceOn_ = (long)(4 * sr_);
            if (spaceOn_ > 0) { room(l, r); --spaceOn_; }
            L[i] = (float)l; R[i] = (float)r;
        }
    }

private:
    struct Dial { std::string k; double lo = 0, hi = 1; bool log = false; };
    struct Run { double gain = 1; std::vector<double> loops; Chan L, R; };
    struct V {
        bool on = false, down = false, first = true;
        unsigned long born = 0; unsigned seen = 0;
        int pitch = 60, root = 0, hop = 0, fade = 0, fadeN = 1, run = -1, was = -1;
        double vel = 1, ratio = 1, t = 0, off = -1, pos = 0, rounds = 0, x = 1, velGain = 1;
        std::array<float, kFft> hL{}, hR{}, oL{}, oR{};             // what was read last; the output being added up, from hop on
        std::array<float, kFft / 2 + 1> part{}; std::array<unsigned char, kFft / 2 + 1> bin{};
        std::array<float, kMaxRuns> w{};
        double vol() const { return velGain; }
    };

    void own() {
        params_ = {{"cpcut", "Filter", "Hz", 60, 20000, 20000}, {"cpatk", "Attack", "s", 0, 3, 0}, {"cprel", "Release", "x", .1, 8, 1},
                   {"cpdrv", "Drive", "%", 0, 100, 0}, {"cpspc", "Space", "%", 0, 100, 0}, {"cpmono", "One note at a time", "", 0, 1, 0, false}};
        for (int i = 0; i < kVersions; i++) params_.push_back({"cpv" + std::to_string(i + 1), "Version " + std::to_string(i + 2), "%", 0, 100, 0, false});
    }
    // where axis i shall be: a dial, or how much of a version there is. (How hard a key was hit is each voice's own)
    double goal(int i) const {
        const int D = (int)dials_.size();
        if (i < D) {
            const Dial& d = dials_[(size_t)i]; const double v = std::max(d.lo, std::min(d.hi, p(d.k)));
            return d.log ? std::log(v / d.lo) / std::log(d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo);
        }
        const int k = i - D - (vel_ ? 1 : 0);
        static const char* const names[kVersions] = {"cpv1", "cpv2", "cpv3", "cpv4"};
        return k >= 0 && k < nv_ ? p(names[k]) / 100 : 0;
    }
    void glide() {
        const double c = 1 - std::exp(-64 / (.012 * sr_));
        for (int i = 0; i < ax_; i++) {
            const double g = goal(i); double& x = now_[(size_t)i];
            if (x == g) continue;
            x += (g - x) * c; if (std::fabs(g - x) < 1e-4) x = g;
            ++moved_;
        }
    }
    const float* cell(int run, int root) const { return mapAt_ + ((size_t)run * roots_.size() + (size_t)root) * kCell; }

    // the levels a run has at a time of the held note, or after it was let go (after >= 0: what letting go takes away by then)
    static void levels(const float* c, double at, float* o, float k, bool add) {
        const int i = std::min(kPts - 2, (int)at); const float f = (float)(at - i) * k, g = k - f;
        const float *a = c + i * kBands, *b = a + kBands;
        if (add) for (int q = 0; q < kBands; q++) o[q] += a[q] * g + b[q] * f; else for (int q = 0; q < kBands; q++) o[q] = a[q] * g + b[q] * f;
    }
    static float most(float has) { return std::max(6.f, std::min(36.f, 36 + (has + 80) * 1.5f)); }   // dB a band can be lifted: what is nearly nothing is noise
    // the weights of the runs for this voice, and which run it reads
    void aim(V& v, double heldAt) {
        double x[kAxes] = {};
        const int D = (int)dials_.size();
        for (int i = 0; i < ax_; i++) x[i] = now_[(size_t)i];
        if (vel_) x[D] = std::max(0.0, std::min(1.0, v.vel));
        weights_.at(x, v.w.data());
        v.velGain = vel_ ? 1 : std::max(0.0, std::min(1.0, v.vel)) / .8;
        v.seen = moved_;
        // looked at now and a little later: at its very start every sound is next to nothing
        const double when[2] = {heldAt, std::min<double>(kHeld - 1, std::max(heldAt + 4, 10.0))};
        float want[2][kBands], has[kBands];
        for (int m = 0; m < 2; m++) want_(v, when[m], want[m]);
        int best = -1; double bd = 1e18, cur = 1e18;
        for (int r = 0; r < (int)runs_.size(); r++) {
            if (!runs_[(size_t)r].L) continue;
            double d = 0;
            for (int m = 0; m < 2; m++) { levels(cell(r, v.root), when[m], has, 1, false); for (int q = 0; q < kBands; q++) {   // taking away is clean; lifting brings noise along, and what is not there can't be lifted at all
                const float h = has[q] * 128, e = std::max(want[m][q] * 128, -90.f) - std::max(h, -90.f);
                d += e <= 0 ? .6 * e * e : 1.5 * e * e + 12 * std::pow(std::max(0.f, e - most(h)), 2);
            } }
            if (r == v.run) cur = d;
            if (d < bd) { bd = d; best = r; }
        }
        if (best < 0) { v.on = false; return; }
        if (v.run < 0) v.run = best;
        else if (best != v.run && v.x >= 1 && bd < cur * .7) { v.was = v.run; v.run = best; v.x = 0; }
    }
    void want_(const V& v, double at, float* o) const {
        std::fill(o, o + kBands, 0.f);
        for (int r = 0; r < (int)runs_.size(); r++) if (std::fabs(v.w[(size_t)r]) > 1e-5f) levels(cell(r, v.root), at, o, v.w[(size_t)r], true);
    }

    double lenOf(const Run& u) const { return (double)u.L->size() / (double)roots_.size(); }
    // one stereo frame of a run's note at `pos` frames after its start, the loop's joint faded
    void read(const Run& u, int root, double pos, double& a, double& b) const {
        const double from = u.loops[(size_t)root * 2] * sr_, to = u.loops[(size_t)root * 2 + 1] * sr_, len = lenOf(u);
        const long base = (long)std::llround(root * len);
        const long N = (long)len;
        auto get = [&](double x, double& l, double& r) {
            const long i = (long)std::floor(x); const double f = x - (double)i;
            auto cub = [&](const std::vector<float>& c) {
                auto at = [&](long k) -> double { return k < 0 || k >= N || base + k >= (long)c.size() ? 0 : c[(size_t)(base + k)]; };
                const double y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
                if (f == 0) return y1;
                const double c1 = .5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - .5 * y3, c3 = .5 * (y3 - y0) + 1.5 * (y1 - y2);
                return ((c3 * f + c2) * f + c1) * f + y1;
            };
            l = cub(*u.L); r = u.R == u.L ? l : cub(*u.R);
        };
        get(pos, a, b);
        const double fade = std::min<double>(kLoopFade, (to - from) / 2);
        if (to > from && pos > to - fade) {   // the two sides are alike there: a straight fade
            double c, d; get(pos - (to - from), c, d);
            const double f = (pos - (to - fade)) / fade;
            a += (c - a) * f; b += (d - b) * f;
        } else if (to <= from) {
            const double e = std::max(0.0, std::min(1.0, ((double)N - 1 - pos) / (.004 * sr_)));
            a *= e; b *= e;
        }
        a *= u.gain; b *= u.gain;
    }

    // the next quarter of a voice's sound: reads kHop frames on, bends the bands of the last kFft and adds them to the output
    void frame(V& v) {
        std::memmove(v.oL.data(), v.oL.data() + kHop, sizeof(float) * (kFft - kHop)); std::fill(v.oL.end() - kHop, v.oL.end(), 0.f);
        std::memmove(v.oR.data(), v.oR.data() + kHop, sizeof(float) * (kFft - kHop)); std::fill(v.oR.end() - kHop, v.oR.end(), 0.f);
        std::memmove(v.hL.data(), v.hL.data() + kHop, sizeof(float) * (kFft - kHop)); std::memmove(v.hR.data(), v.hR.data() + kHop, sizeof(float) * (kFft - kHop));
        const double step = v.ratio * bendNow_;
        const Run& u = runs_[(size_t)v.run];
        const double to = u.loops[(size_t)v.root * 2 + 1] * sr_, from = u.loops[(size_t)v.root * 2] * sr_;
        for (int i = 0; i < kHop; i++) {
            double a, b; read(u, v.root, v.pos, a, b);
            if (v.x < 1 && v.was >= 0) {
                double c, d; read(runs_[(size_t)v.was], v.root, v.pos, c, d);
                a = c + (a - c) * v.x; b = d + (b - d) * v.x; v.x += 1 / (.03 * sr_);
            }
            v.hL[(size_t)(kFft - kHop + i)] = (float)a; v.hR[(size_t)(kFft - kHop + i)] = (float)b;
            v.pos += step;
            if (to > from && v.pos >= to) { v.pos -= to - from; v.rounds += 1; }
        }
        // the middle of the frame, in the recording's time
        double mid = v.pos - step * kFft / 2, rounds = v.rounds;
        if (rounds > 0 && mid < from) { mid += to - from; rounds -= 1; }
        const double sec = std::max(0.0, mid / sr_), at = std::min<double>(kHeld - 1, pointAt(sec, kHeld, held_));
        if (v.seen != moved_ ) aim(v, at);
        if (!v.on) return;
        float want[kBands], has[kBands], db[kBands];
        want_(v, at, want);
        levels(cell(v.run, v.root), at, has, 1, false);
        if (v.x < 1 && v.was >= 0) { float h2[kBands]; levels(cell(v.was, v.root), at, h2, 1, false); for (int q = 0; q < kBands; q++) has[q] = (float)(h2[q] + (has[q] - h2[q]) * v.x); }
        for (int q = 0; q < kBands; q++) db[q] = (want[q] - has[q]) * 128;
        if (rounds > 0) {   // a sound that dies away while it is held goes on doing so, band by band
            float e0[kBands], e1[kBands];
            want_(v, pointAt(from / sr_, kHeld, held_), e0); want_(v, std::min<double>(kHeld - 1, pointAt(to / sr_, kHeld, held_)), e1);
            double all = 0; for (int q = 0; q < kBands; q++) all += (e1[q] - e0[q]) * 128;
            if (all / kBands < -1) for (int q = 0; q < kBands; q++) db[q] += (float)(std::min(0.f, e1[q] - e0[q]) * 128 * rounds);
        }
        const bool gone = !v.down && v.off >= 0;
        bool heard = !gone;
        if (gone) {
            const double since = std::max(0.0, (v.t - v.off + kHop) / sr_ / std::max(.1, p("cprel")));
            float r0[kBands], r1[kBands];
            want_(v, kHeld - 1, r0); want_(v, kHeld + std::min<double>(kRel - 1, pointAt(since, kRel, rel_)), r1);
            const double last = since > rel_ * .8 ? (since / rel_ - .8) * 5 : 0;   // the end of what was measured: down to nothing
            for (int q = 0; q < kBands; q++) { db[q] += std::min(0.f, r1[q] - r0[q]) * 128 - (float)(last * 70); if (db[q] + has[q] * 128 > -95) heard = true; }
            if (since > rel_ * 1.02) heard = false;
        }
        if (!heard) { if (!v.fade) v.fade = v.fadeN = kHop; }
        if (to <= from && v.pos > held_ * sr_ + kFft) { v.on = false; return; }   // it died away by itself
        const auto& w = hann();
        bool bend = false;
        for (int q = 0; q < kBands; q++) if (std::fabs(db[q]) > .02f) bend = true;
        if (!bend) {
            for (int i = 0; i < kFft; i++) { const float g = (float)(w[(size_t)i] * w[(size_t)i] / 1.5); v.oL[(size_t)i] += v.hL[(size_t)i] * g; v.oR[(size_t)i] += v.hR[(size_t)i] * g; }
            return;
        }
        float g[kBands];
        for (int q = 0; q < kBands; q++) { g[q] = std::exp(std::max(-90.f, std::min(most(has[q] * 128), db[q])) * .115129255f); }
        for (int i = 0; i < kFft; i++) { re_[(size_t)i] = v.hL[(size_t)i] * (float)w[(size_t)i]; im_[(size_t)i] = v.hR[(size_t)i] * (float)w[(size_t)i]; }
        fft_.run(re_.data(), im_.data(), false);
        for (int k = 0; k <= kFft / 2; k++) {   // left in the real part, right in the imaginary: the same real gain on a bin and its mirror
            const int b = v.bin[(size_t)k]; const float x = g[b] + (g[b + 1] - g[b]) * v.part[(size_t)k];
            re_[(size_t)k] *= x; im_[(size_t)k] *= x;
            if (k > 0 && k < kFft / 2) { re_[(size_t)(kFft - k)] *= x; im_[(size_t)(kFft - k)] *= x; }
        }
        fft_.run(re_.data(), im_.data(), true);
        for (int i = 0; i < kFft; i++) { const float q = (float)(w[(size_t)i] / 1.5); v.oL[(size_t)i] += re_[(size_t)i] * q; v.oR[(size_t)i] += im_[(size_t)i] * q; }
    }

    void room(double& l, double& r) {   // four delays that feed each other, dark: a small room
        double t[4], s = 0;
        for (int i = 0; i < 4; i++) { t[i] = space_[(size_t)(i * kSpace + ((spaceAt_ - tap_[(size_t)i]) & (kSpace - 1)))]; s += t[i]; }
        const double in[2] = {l * mix_, r * mix_};
        for (int i = 0; i < 4; i++) {
            double x = (t[i] - s * .5) * .86 + in[i & 1];
            damp_[(size_t)i] = dsp::flush(damp_[(size_t)i] + (x - damp_[(size_t)i]) * .45);
            space_[(size_t)(i * kSpace + (spaceAt_ & (kSpace - 1)))] = (float)damp_[(size_t)i];
        }
        ++spaceAt_;
        l += (t[0] + t[2] * .7) * .7; r += (t[1] + t[3] * .7) * .7;
    }

    static constexpr int kSpace = 16384;   // 53 ms at up to 192 kHz, and a bit
    std::vector<ParamInfo> params_;
    std::vector<Dial> dials_;
    std::vector<Run> runs_;
    std::vector<int> roots_;
    Weights weights_;
    Chan map_; const float* mapAt_ = nullptr;
    double held_ = 2.5, rel_ = 1.5; bool vel_ = false; int nv_ = 0, ax_ = 0;
    std::array<double, kAxes> now_{};
    unsigned moved_ = 1;
    V v_[kVoices];
    unsigned long age_ = 0, clock_ = 0;
    double bendNow_ = 1, cut_ = 20000, cutSet_ = 0, drive_ = 0, mix_ = 0;
    dsp::Svf fl_, fr_;
    dsp::ComplexFft<float> fft_;
    std::array<float, kFft> re_{}, im_{};
    std::vector<float> space_ = std::vector<float>(4 * kSpace, 0.f);
    std::array<int, 4> tap_{}; std::array<double, 4> damp_{};
    int spaceAt_ = 0; long spaceOn_ = 0;
};

REGISTER_AL_INSTRUMENT("pcopy", PlugCopy);

}  // namespace inst
}  // namespace al
