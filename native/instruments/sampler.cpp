// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Sampler (preset "sampler"), native (task NI): the app's sampPlay (Classic, One-shot and Grains), written fresh in
// C++ on native/dsp.
//   Classic: the sample from Start to End, looped between them while the key is held (Loop, on by default), with a
//     short crossfade at the loop point (the web version has none: it can click there). Loop off: it plays to Start..End
//     or to the note's end, whichever comes first, and the release lets the rest of the sample ring.
//   One-shot: Start to End once, however short the note.
//   Grains: Hann-windowed grains at Density per second, Grain size long, from Position (moved by Scan as the note goes
//     on, scattered by Spray, which also spreads them in the stereo field), each with its own Pitch spray (cents).
//   Rev plays the sample backwards. Key 60 plays it at its own pitch; Tune moves it.
// Each voice has its own filter (Off, LP, HP, BP; Frequency, Resonance; Env amount opens it at the note's start and it
// closes over Decay; an LFO moves it up to +-2 octaves) and its own amp envelope (Attack, Decay, Sustain, Release;
// the release waits for the attack, as the app's does, and ends at silence instead of stopping at -26 dB).
// The sample: the app's three built-in ones ('@choir', '@glass', '@rain': the page's sampleBuf generators, made here
// at the engine's rate, once per process) or the user's own file (setSample, from the project's "sfile").
// Knobs glide on sounding voices (H20, about 5 ms): Tune, Frequency, Resonance, Env amount, LFO amount and rate,
// Sustain, Level; the grain knobs reach the next grain (a grain is 10 to 500 ms long). 16 voices; a 17th note takes
// the oldest after a 3 ms fade. Pitch bend and the mod wheel as the other built-in instruments; velocity scales the level.
// Task NP 2: key and velocity zones with round robin (FT-F24, "npz"), Classic and One-shot; Grains ignores them as the page does.
// Zones of a sampled instrument (SoundFont, SFZ) say more, each key optional; a zone without them sounds as it always did:
//   ly layer: zones of one range in different layers sound together, in the same one they take turns
//   ct cents, kt cents per key (100), db level, pan -1..1, vt how much velocity counts (0..1, squared as those formats have it)
//   o where it starts, ls and le the loop, all in seconds; lm 0 no loop, 1 loop, 2 loop until the key goes up, 3 plays whole
//   env [attack, hold, decay, sustain, release]: Attack and Release then only lengthen it, Sustain lowers it
//   rv the other way round from Rev: this one backwards (a slice; the loop points are not used then)
//   fc Hz and fq dB: a low-pass of its own, moved by Frequency; xg notes of one number (hi-hats) stop each other
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#include "../dsp/al_dsp.h"
#include "builtin_samples.h"
#include "instrument.h"
#include "../dsp/al_sincread.h"

namespace al {
namespace inst {

namespace {
// the band-limited read's table is built when the program starts, never on the audio thread (task NB, 8 Dec)
[[maybe_unused]] const bool kSincWarm = (dsp::sincBank(), true);
using Chan = smp::Chan;

using smp::Buf;
using smp::builtIn;

constexpr int kPoly = 16, kRich = 32, kGrains = 384, kGrid = 16, kHann = 1024;
}  // namespace

class Sampler : public Instrument {
    struct Zone;
public:
    Sampler() { for (int i = 0; i <= kHann; i++) hann_[i] = .5 - .5 * std::cos(dsp::kTau * i / kHann); }
    const std::vector<ParamInfo>& params() const override {
        static const std::vector<ParamInfo> P = {
            {"tune", "Tune", "st", -24, 24, 0}, {"start", "Start", "x%", 0, 1, 0}, {"end", "End", "x%", 0, 1, 1},
            {"pos", "Position", "x%", 0, 1, .3, false}, {"size", "Grain size", "s", .01, .5, .09, false},
            {"dens", "Density", "/s", 2, 60, 18, false}, {"spray", "Spray", "%", 0, 100, 15, false},
            {"scan", "Scan", "%", -100, 100, 10, false}, {"prand", "Pitch spray", "ct", 0, 100, 5, false},
            {"cut", "Frequency", "Hz", 100, 18000, 12000}, {"a", "Attack", "s", .001, 4, .01}, {"r", "Release", "s", .01, 6, .4},
            {"gain", "Level", "x%", 0, 1, .6}, {"d", "Decay", "s", .01, 4, .3, false}, {"s", "Sustain", "x%", 0, 1, 1},
            {"res", "Resonance", "", .1, 20, .7}, {"fenv", "Env amount", "%", 0, 100, 0}, {"lfor", "LFO rate", "Hz", .05, 20, 4, false},
            {"lfoa", "LFO amount", "%", 0, 100, 0}};
        return P;
    }
    void setText(const std::string& key, const std::string& v) override {
        if (key == "zrr") zrand_ = v == "rand";   // task NP 2: round robin in turn or random
        else if (key == "mode") mode_ = v == "grain" ? 2 : v == "oneshot" ? 1 : 0;
        else if (key == "ftype") ft_ = v == "off" ? 0 : v == "highpass" ? 2 : v == "bandpass" ? 3 : 1;
        else if (key == "buf") { bufId_ = v; if (!v.empty() && v[0] == '@') useBuiltIn(); else buf_ = Buf(); }   // the user's: setSample brings it
    }
    void setJson(const JValue& o) override {
        loop_ = -1; rev_ = false;   // Loop: null in the project means "the mode's own" (on in Classic)
        zrand_ = false;
        Instrument::setJson(o);
        // task NP 2: the key and velocity zones (FT-F24), "npz" from the page: [{f (own file) | b (built-in), lo, hi, root, vlo, vhi}]
        zones_.clear(); zlast_.clear(); rich_ = false;
        if (o["npz"].t == JValue::Array)
            for (const JValue& z : o["npz"].a) {
                Zone Z; Z.lo = (int)z["lo"].num(0); Z.hi = (int)z["hi"].num(127); Z.root = (int)z["root"].num(60);
                Z.vlo = (int)z["vlo"].num(1); Z.vhi = (int)z["vhi"].num(127);
                more(z, Z);
                if (z["b"].t == JValue::String && !z["b"].s.empty() && z["b"].s[0] == '@') Z.b = builtIn(z["b"].s, sr_);
                zones_.push_back(Z);
            }
    }
    void setZoneSample(size_t i, Chan L, Chan R) override {
        if (i >= zones_.size() || !L || L->empty()) return;
        zones_[i].b.L = L; zones_[i].b.R = R && R->size() == L->size() ? R : L;
    }
    void setSample(Chan L, Chan R) override {
        if (!L || L->empty()) return;
        buf_.L = L; buf_.R = R && R->size() == L->size() ? R : L;
    }

protected:
    void setExtra(const std::string& key, double v) override {
        if (key == "rev") rev_ = v != 0;
        else if (key == "loop") loop_ = v != 0 ? 1 : 0;
    }
    void reset() override {
        for (V& v : v_) v.on = false;
        for (G& g : g_) g.on = false;
        for (dsp::Smoother* s : {&tune_, &cut_, &res_, &fenv_, &lfoa_, &lfor_, &sus_, &gain_}) s->setTime(5, sr_);
        settle();
        age_ = 0; k_ = 0; rng_ = 0x2545F491u; zrng_ = 0x9E3779B9u; zlast_.clear();
        if (!bufId_.empty() && bufId_[0] == '@') useBuiltIn();
        shared();
    }
    void settle() override {
        tune_.snap(p("tune")); cut_.snap(std::log(p("cut"))); res_.snap(p("res")); fenv_.snap(p("fenv"));
        lfoa_.snap(p("lfoa")); lfor_.snap(p("lfor")); sus_.snap(p("s")); gain_.snap(p("gain"));
        shared();
    }
    void changed(const std::string& key) override {
        const double x = p(key);
        if (key == "tune") tune_.set(x); else if (key == "cut") cut_.set(std::log(x)); else if (key == "res") res_.set(x);
        else if (key == "fenv") fenv_.set(x); else if (key == "lfoa") lfoa_.set(x); else if (key == "lfor") lfor_.set(x);
        else if (key == "s") sus_.set(x); else if (key == "gain") gain_.set(x);
    }
    void onNoteOn(int pitch, double vel) override {
        // task NP 2: with zones (not in Grains, as the page): every zone that holds the note and its velocity sounds, one per
        // range; zones sharing a range take turns (in turn, or at random never twice in a row), each at its root's pitch
        if (!zones_.empty() && mode_ != 2) {
            const int v127 = std::max(1, std::min(127, (int)std::lround(vel * 127)));
            const unsigned long before = age_;
            std::vector<std::pair<int64_t, std::vector<int>>> G;
            for (int i = 0; i < (int)zones_.size(); i++) {
                const Zone& z = zones_[i];
                if (!z.b.L || z.b.L->size() < 16 || pitch < z.lo || pitch > z.hi || v127 < z.vlo || v127 > z.vhi) continue;
                const int64_t k = ((int64_t)z.layer << 32) | ((int64_t)z.lo << 24) | ((int64_t)z.hi << 16) | ((int64_t)z.vlo << 8) | (int64_t)z.vhi;
                auto it = std::find_if(G.begin(), G.end(), [k](const std::pair<int64_t, std::vector<int>>& g) { return g.first == k; });
                if (it == G.end()) G.push_back({k, {i}}); else it->second.push_back(i);
            }
            for (auto& g : G) {
                const int n = (int)g.second.size();
                int pick = 0;
                if (n > 1) {
                    auto f = zlast_.find(g.first); const int last = f == zlast_.end() ? -1 : f->second;
                    if (zrand_) { pick = (int)(zrnd() * (n - 1)); if (last >= 0 && pick >= last) pick++; pick = std::min(pick, n - 1); }
                    else pick = (last + 1) % n;
                    zlast_[g.first] = pick;
                }
                const Zone& z = zones_[g.second[pick]];
                if (z.group) for (V& v : v_) if (v.on && !v.fade && v.group == z.group && v.born <= before) v.fade = v.fadeN = std::max(1, (int)(.006 * sr_));
                startVoice(pitch, vel, z.b, std::exp2(((tuned(pitch) - z.root) * z.perKey + z.cents) / 1200.0), z.rich ? &z : nullptr);
            }
            return;
        }
        startVoice(pitch, vel, buf_, std::exp2((tuned(pitch) - 60) / 12.0));
    }
    void startVoice(int pitch, double vel, const Buf& sb, double base, const Zone* z = nullptr) {
        if (!sb.L || sb.L->size() < 16) return;
        V* slot = nullptr; int live = 0;
        for (V& v : v_) if (v.on && !v.fade) live++;
        for (V& v : v_) if (!v.on) { slot = &v; break; }
        if (live >= (rich_ ? kRich : kPoly) || !slot) {
            V* old = nullptr;
            for (V& v : v_) if (v.on && !v.fade && (!old || v.born < old->born)) old = &v;
            if (old) old->fade = old->fadeN = std::max(1, (int)(.003 * sr_));
            if (!slot) { slot = old; kill(*slot); }
        }
        V& v = *slot;
        const int idx = (int)(slot - v_);
        v = V();
        v.on = true; v.born = ++age_; v.pitch = pitch; v.vel = vel; v.mode = mode_; v.rev = rev_ != (z && z->back); v.buf = sb;
        v.base = base;
        const double N = (double)sb.L->size(), lo = std::min(p("start"), p("end")), hi = std::max(p("start"), p("end"));
        v.s0 = (v.rev ? 1 - hi : lo) * N; v.s1 = (v.rev ? 1 - lo : hi) * N;
        if (v.s1 - v.s0 < 64) { v.s1 = std::min(N, v.s0 + 64); v.s0 = std::max(0.0, v.s1 - 64); }   // Start = End: a 64-frame loop, never none
        v.pos = v.s0;
        v.loop = v.mode == 0 && (loop_ < 0 ? true : loop_ == 1);
        v.atkN = std::max(1.0, p("a") * sr_);
        v.fl.reset(); v.fr.reset();
        if (z) ownSound(v, *z);
        v.nextGrain = 0;
        voiceGrid(v);
        (void)idx;
    }
    void onNoteOff(int pitch) override {
        for (V& v : v_) if (v.on && !v.fade && !v.held && v.pitch == pitch && v.mode != 1 && !v.whole) { v.held = true; v.relWait = true; }
    }
    void onAllOff() override { for (V& v : v_) if (v.on && !v.fade) v.fade = v.fadeN = std::max(1, (int)(.005 * sr_)); }

    bool shortLiveBlocks() const override { return true; }
    void renderSpan(float* L, float* R, int n) override {
        for (int i = 0; i < n; i++) {
            tune_.tick(); cut_.tick(); res_.tick(); fenv_.tick(); lfoa_.tick(); lfor_.tick();
            const double susKnob = sus_.tick(), g = gain_.tick();
            const double pm = pitchMod(sr_), tf = std::exp2(tune_.v / 12) * pm;
            const bool gridNow = (k_++ % kGrid) == 0;
            if (gridNow) grid();
            // the grains, each into its voice's sum
            for (V& v : v_) v.gl = v.gr = 0;
            if (anyGrain_) {
                anyGrain_ = false;
                for (G& gr : g_) {
                    if (!gr.on) continue;
                    V& v = v_[gr.v];
                    const double w = win(gr.age / gr.len);
                    double a, b; read(v, gr.pos, a, b, gr.inc * tf);
                    v.gl += a * w * gr.pl; v.gr += b * w * gr.pr;
                    gr.pos += gr.inc * tf; gr.age += 1;
                    if (gr.age >= gr.len || gr.pos >= (double)v.buf.L->size()) gr.on = false; else anyGrain_ = true;
                }
            }
            double sl = 0, sr = 0;
            for (int vi = 0; vi < kRich + 4; vi++) {
                V& v = v_[vi];
                if (!v.on) continue;
                const double t = v.age / sr_;
                double xl = 0, xr = 0;
                if (v.mode == 2) {
                    // a new grain when its time has come (while the voice sounds)
                    if (!v.rel || v.relV > 0) {
                        if (v.age >= v.nextGrain) { spawn(v, vi, t); v.nextGrain += sr_ / std::max(.5, p("dens")); }
                    }
                    xl = v.gl; xr = v.gr;
                } else {
                    const double N = (double)v.buf.L->size();
                    double a, b; read(v, v.pos, a, b, v.base * tf);
                    if (v.loop && v.xf > 0 && v.pos > v.s1 - v.xf) {   // crossfade into the loop's start
                        const double f = (v.pos - (v.s1 - v.xf)) / v.xf;
                        double c, d; read(v, v.pos - (v.s1 - v.s0), c, d, v.base * tf);
                        a = a * (1 - f) + c * f; b = b * (1 - f) + d * f;
                    }
                    const double edge = std::min(1.0, (N - 1 - v.pos) / (.002 * sr_));   // the sample's own end: no click
                    xl = a * std::max(0.0, edge); xr = b * std::max(0.0, edge);
                    v.pos += v.base * tf;
                    if (v.loop && v.pos >= v.s1) v.pos = v.s0 + std::fmod(v.pos - v.s0, v.s1 - v.s0);   // a looped note keeps looping through its release
                    if (!v.loop && v.pos >= v.s1 && !v.rel) v.relWait = true;   // the region played: release (One-shot, Classic without Loop)
                    if (v.pos >= N - 1) { kill(v); continue; }
                }
                // the amp envelope: linear attack, then towards Sustain over Decay; the release (after the attack) to silence
                double lv;
                if (v.age < v.atkN) lv = v.age / v.atkN;
                else if (v.age < v.holdN) lv = 1;
                else { const double sus = v.sus * susKnob; lv = sus + (1 - sus) * v.dec; v.dec = dsp::flush(v.dec * v.dcC); }
                if (v.relWait && v.age >= v.atkN) { v.relWait = false; v.rel = true; v.relFrom = lv; v.relV = 1; if (v.tail) v.loop = false; }
                if (v.rel) { v.relV = -.01 + (v.relV + .01) * v.rlC; lv = v.relFrom * std::max(0.0, v.relV); }
                // the filter: Frequency, opened by Env amount at the start, moved by the LFO
                if (v.ft) {
                    v.fl.tick(xl); v.fr.tick(xr);
                    xl = v.ft == 1 ? v.fl.lp : v.ft == 2 ? v.fl.hp : v.fl.bp * v.fl.k;
                    xr = v.ft == 1 ? v.fr.lp : v.ft == 2 ? v.fr.hp : v.fr.bp * v.fr.k;
                }
                v.fe = dsp::flush(v.fe * v.dcC);
                double y = v.vel * lv;
                if (v.fade) { y *= (double)v.fade / v.fadeN; if (--v.fade == 0) { kill(v); continue; } }
                sl += xl * y * v.gl0; sr += xr * y * v.gr0;
                v.age += 1;
                if (v.rel && v.relV <= 0) kill(v);
            }
            L[i] = (float)(sl * g); R[i] = (float)(sr * g);
        }
    }

private:
    struct V {
        bool on = false, held = false, rel = false, relWait = false, loop = false, rev = false;
        int fade = 0, fadeN = 0, mode = 0, pitch = 60, ft = 1; unsigned long born = 0;
        double vel = 1, base = 1, age = 0, atkN = 1, dec = 1, dcC = 0, rlC = 0, relFrom = 0, relV = 1, fe = 1, lfo = 0;
        double pos = 0, s0 = 0, s1 = 0, xf = 0, nextGrain = 0, gl = 0, gr = 0;
        // of a sampled instrument's zone
        bool whole = false, tail = false, env = false; int group = 0;
        double gl0 = 1, gr0 = 1, sus = 1, holdN = 0, zdc = 0, zrl = 0, fc = 1, fq = 1;
        Buf buf;
        dsp::Svf fl, fr;
    };
    struct G { bool on = false; int v = 0; double pos = 0, inc = 1, age = 0, len = 1, pl = 1, pr = 1; };

    double rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return (double)rng_ / 4294967296.0; }
    double win(double x) const { const double f = std::max(0.0, std::min(1.0, x)) * kHann; const int i = std::min(kHann - 1, (int)f); return hann_[i] + (hann_[i + 1] - hann_[i]) * (f - i); }
    void useBuiltIn() { buf_ = builtIn(bufId_ == "@glass" || bufId_ == "@rain" ? bufId_ : std::string("@choir"), sr_); }
    void kill(V& v) { v.on = false; for (G& g : g_) if (g.on && &v_[g.v] == &v) g.on = false; }
    // a 4-point cubic read of the voice's sample (backwards when Rev is on); silence outside it. Pitched up (speed above 1):
    // the band-limited read of dsp/al_sincread.h (task NB, 8 Dec: lane N's SQRD), so high notes do not fold back
    void read(const V& v, double x, double& a, double& b, double speed) const {
        const std::vector<float>& l = *v.buf.L; const std::vector<float>& r = *v.buf.R;
        const long N = (long)l.size(), i = (long)std::floor(x); const double f = x - i;
        auto at = [&](const std::vector<float>& c, long k) -> double { if (k < 0 || k >= N) return 0; return c[v.rev ? N - 1 - k : k]; };
        auto cub = [&](const std::vector<float>& c) {
            const double y0 = at(c, i - 1), y1 = at(c, i), y2 = at(c, i + 1), y3 = at(c, i + 2);
            const double c1 = .5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - .5 * y3, c3 = .5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * f + c2) * f + c1) * f + y1;
        };
        if (speed > 1.0001) {
            a = dsp::sincRead(sb_, [&](long k) { return at(l, k); }, x, speed, v.rev ? nullptr : l.data(), N);
            b = &r == &l ? a : dsp::sincRead(sb_, [&](long k) { return at(r, k); }, x, speed, v.rev ? nullptr : r.data(), N);
            return;
        }
        a = cub(l); b = &r == &l ? a : cub(r);
    }
    const dsp::SincBank& sb_ = dsp::sincBank();   // built here, off the audio thread
    // a grain for voice v at the note's time t: Position moved by Scan, scattered by Spray; Pitch spray; a place in the field
    void spawn(V& v, int vi, double t) {
        G* gr = nullptr;
        for (G& x : g_) if (!x.on) { gr = &x; break; }
        if (!gr) return;
        const double N = (double)v.buf.L->size(), spray = p("spray"), sz = p("size") * (.9 + rnd() * .2);
        const double ps = dsp::clampd(p("pos") + p("scan") / 100 * t * .1 + (rnd() - .5) * spray / 100 * .4, 0, 1);
        const double inc = v.base * std::exp2((rnd() - .5) * p("prand") / 1200 * 2);
        gr->on = true; gr->v = vi; gr->age = 0; gr->len = std::max(16.0, sz * sr_); gr->inc = inc;
        gr->pos = std::max(0.0, std::min((v.rev ? 1 - ps : ps) * N, N - sz * sr_ * v.base));
        double pl, pr; dsp::panGains((rnd() - .5) * std::min(1.0, spray / 60), pl, pr);
        const double gn = 1 / std::sqrt(std::max(1.0, p("dens") * p("size")));
        gr->pl = pl * 1.41421356 * gn; gr->pr = pr * 1.41421356 * gn;
        anyGrain_ = true;
    }
    // every 16 frames (a global counter, so any block size gives the same bits): the voices' filters and rates
    void shared() {
        const double Dt = std::max(.01, p("d")) / 3, Rt = std::max(.01, p("r")) / 3;
        dcC_ = std::exp(-1 / (Dt * sr_)); rlC_ = std::exp(-1 / (Rt * sr_));
        gCut_ = std::exp(cut_.v); gQ_ = ft_ == 3 ? res_.v : std::pow(10.0, res_.v / 20); gFe_ = fenv_.v / 100 * 5; gLa_ = lfoa_.v / 100 * 2;
    }
    void voiceGrid(V& v) {
        v.dcC = v.env ? v.zdc : dcC_; v.rlC = v.env ? v.zrl : rlC_; v.ft = ft_;
        v.xf = std::max(0.0, std::min({.01 * sr_, (v.s1 - v.s0) / 4, v.s0}));
        if (!ft_) return;
        const double oct = gFe_ * v.fe + gLa_ * std::sin(dsp::kTau * v.lfo);
        const double fc = std::min(ft_ == 1 ? 18000.0 : 20000.0, gCut_ * v.fc * std::exp2(oct));
        v.fl.set(fc, gQ_ * v.fq, sr_); v.fr.g = v.fl.g; v.fr.k = v.fl.k; v.fr.a1 = v.fl.a1; v.fr.a2 = v.fl.a2; v.fr.a3 = v.fl.a3;
    }
    void grid() {
        shared();
        const double lr = lfor_.v * kGrid / sr_;
        for (V& v : v_) {
            if (!v.on) continue;
            v.lfo += lr; v.lfo -= std::floor(v.lfo);
            voiceGrid(v);
        }
    }

    V v_[kRich + 4];
    G g_[kGrains];
    Buf buf_;
    std::string bufId_ = "@choir";
    int mode_ = 0, ft_ = 1, loop_ = -1;
    bool rev_ = false, anyGrain_ = false;
    double hann_[kHann + 1];
    double dcC_ = 0, rlC_ = 0, gCut_ = 12000, gQ_ = 1, gFe_ = 0, gLa_ = 0;
    dsp::Smoother tune_, cut_, res_, fenv_, lfoa_, lfor_, sus_, gain_;
    unsigned long age_ = 0, k_ = 0;
    uint32_t rng_ = 0x2545F491u;
    // task NP 2: zones
    struct Zone {
        Buf b; int lo = 0, hi = 127, root = 60, vlo = 1, vhi = 127;
        int layer = 0, group = 0, loop = -1;
        bool rich = false, env = false, back = false;
        double cents = 0, perKey = 100, gain = 1, pan = 0, velTrack = -1, from = 0, ls = 0, le = 0, a = 0, h = 0, d = 0, s = 1, r = 0, fc = 0, fq = 0;
    };
    void more(const JValue& z, Zone& Z) {
        auto num = [&](const char* k, double& to) { if (z[k].t != JValue::Number || !std::isfinite(z[k].n)) return; to = z[k].n; Z.rich = true; };
        double ly = 0, xg = 0, lm = -1, db = 0;
        num("ly", ly); num("xg", xg); num("lm", lm); num("db", db);
        num("ct", Z.cents); num("kt", Z.perKey); num("pan", Z.pan); num("vt", Z.velTrack); num("o", Z.from); num("ls", Z.ls); num("le", Z.le);
        num("fc", Z.fc); num("fq", Z.fq);
        if (z["rv"].t == JValue::Bool ? z["rv"].b : z["rv"].num(0) != 0) Z.back = Z.rich = true;
        Z.layer = (int)std::clamp(ly, 0.0, 1e6); Z.group = (int)std::clamp(xg, 0.0, 1e6); Z.loop = (int)std::clamp(lm, -1.0, 3.0);
        Z.gain = std::pow(10.0, std::clamp(db, -144.0, 48.0) / 20); Z.pan = std::clamp(Z.pan, -1.0, 1.0); Z.cents = std::clamp(Z.cents, -12000.0, 12000.0);
        Z.perKey = std::clamp(Z.perKey, -1200.0, 1200.0);
        if (z["env"].t == JValue::Array && z["env"].a.size() == 5) {
            const auto& e = z["env"].a; Z.env = Z.rich = true;
            Z.a = std::clamp(e[0].num(0), 0.0, 100.0); Z.h = std::clamp(e[1].num(0), 0.0, 100.0); Z.d = std::clamp(e[2].num(0), 0.0, 100.0);
            Z.s = std::clamp(e[3].num(1), 0.0, 1.0); Z.r = std::clamp(e[4].num(0), 0.0, 100.0);
        }
        rich_ = rich_ || Z.rich;
    }
    void ownSound(V& v, const Zone& z) {
        const double N = (double)v.buf.L->size();
        v.group = z.group;
        if (z.velTrack >= 0) { const double t = std::min(1.0, z.velTrack); v.vel = 1 - t + t * v.vel * v.vel; }
        double pl, pr; dsp::panGains(z.pan, pl, pr);
        v.gl0 = z.gain * pl * 1.41421356; v.gr0 = z.gain * pr * 1.41421356;
        if (z.fc > 0) { v.fc = z.fc / 18000; v.fq = std::pow(10.0, std::clamp(z.fq, 0.0, 40.0) / 20); }
        if (z.env) {
            v.env = true; v.sus = z.s;
            v.atkN = std::max(1.0, std::max(z.a, p("a")) * sr_); v.holdN = v.atkN + z.h * sr_;
            v.zdc = std::exp(-3 / (std::max(.003, z.d) * sr_));
            v.zrl = std::exp(-3 / (std::max(.01, z.r + p("r") - .01) * sr_));
        }
        if (v.rev || v.mode != 0) return;
        if (z.from > 0) v.pos = std::min(N - 2, v.pos + z.from * sr_);
        if (z.loop < 0) return;
        v.whole = z.loop == 3; v.tail = z.loop == 2;
        v.loop = (z.loop == 1 || z.loop == 2) && z.ls >= 0 && z.le * sr_ <= N && (z.le - z.ls) * sr_ >= 2;
        if (v.loop) { v.s0 = z.ls * sr_; v.s1 = z.le * sr_; }
        else { v.s0 = 0; v.s1 = N; }
    }
    std::vector<Zone> zones_;
    std::map<int64_t, int> zlast_;
    bool rich_ = false;
    bool zrand_ = false;
    uint32_t zrng_ = 0x9E3779B9u;
    double zrnd() { zrng_ ^= zrng_ << 13; zrng_ ^= zrng_ >> 17; zrng_ ^= zrng_ << 5; return (double)zrng_ / 4294967296.0; }
};

REGISTER_AL_INSTRUMENT("sampler", Sampler);

}  // namespace inst
}  // namespace al
