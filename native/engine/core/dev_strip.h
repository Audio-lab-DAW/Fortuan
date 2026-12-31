// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Strip (30 Dec 2026): the Drum Bus grown into a whole channel, "job" says which. Drums is the Drum Bus itself, bit for bit
// (dev_gdb.h). Vocal and Master are chains of six stages with one dial each, in the order the sound goes through them:
//   Vocal   Clean   a low cut from 30 to 130 Hz, and up to 14 dB less between the words
//           S       a de-esser: the band over 5.5 kHz against the whole voice, so it works the same loud or soft
//           Even    a compressor and what it takes, given back
//           Body    -100 to 100 at 220 Hz        Air   a shelf over 9 kHz        Space   a small room beside the voice
//   Master  Low     the lows to the middle and a little up       Tilt   darker or brighter round 900 Hz
//           Glue    a slow compressor       Warm   a soft curve with a little of the second overtone       Wide   the sides over 250 Hz
//           Loud    up to 12 dB louder into the Limiter's own engine (dev_limiter.h), 1 dB under full scale
// A dial at 0 is a stage that is away: with all at 0 what comes in goes out untouched (Master: as late as its limiter looks ahead).
// Every dial glides. Read once every 32 samples: a few numbers, no allocation while it plays.
#pragma once
#include "shelf.h"
#include <memory>

#include "../../instruments/space.h"
#include "dev_gdb.h"
#include "dev_limiter.h"

namespace al {
namespace strip {
constexpr double kTau = 6.283185307179586, kDb = 0.11512925464970229;
inline double dbOf(double a) { return a > 1e-6 ? 8.685889638065035 * std::log(a) : -120; }

struct Svf {   // two poles that may move while they sound; one for each side
    double a1 = 1, a2 = 0, a3 = 0, k = 1.414, s[2][2] = {}, lp = 0, bp = 0;
    void set(double hz, double q, double sr) { const double g = std::tan(kTau / 2 * std::min(.46, hz / sr)); k = 1 / q; a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    void tick(int c, double x) { double* z = s[c]; const double v = x - z[1]; bp = a1 * z[0] + a2 * v; lp = z[1] + a2 * z[0] + a3 * v; z[0] = 2 * bp - z[0]; z[1] = 2 * lp - z[1]; }
    double hp(double x) const { return x - k * bp - lp; }
    void rest() { std::memset(s, 0, sizeof s); }
    void tidy() { for (auto& c : s) for (double& v : c) if (std::fabs(v) < 1e-20) v = 0; }
};

struct Strip : gdb::Bus {
    enum { Drums, Vocal, Master };
    static constexpr int kStages = 6, kCt = 32;
    static constexpr const char* kKey[3][kStages] = {{}, {"clean", "ess", "even", "body", "air", "room"}, {"low", "tilt", "glue", "warm", "wide", "loud"}};

    int job = Drums, idx[kStages] = {}; bool begun = false;
    double v[kStages] = {}, v0[kStages] = {}, t[kStages] = {}, mixV = 1, mixT = 1, outV = 1, outT = 1, step = 0;
    Svf cut, ess, essAll, body, air, lowS, side; Svf mono; double gate = 0, tame = 0, env = 0, slow = 0, cy = 0, cs = 0, fastE = 0, allE = 0;
    double aF = 0, rF = 0, rG = 0, aC = 0, rC = 0, rS = 0, rA = 0, rE = 0, wx[2] = {}, wF[2] = {}, wy[2] = {}, dcx[2] = {}, dcy[2] = {}, dcA = 0;
    std::unique_ptr<inst::SpaceRoom> room; std::unique_ptr<mlim::Core> lim; std::vector<float> a, b, c, dry[2]; size_t dAt = 0;
    struct Loud { std::unique_ptr<mlim::Core> lim; std::vector<float> a, b, c, dry[2]; }; Brought<std::unique_ptr<inst::SpaceRoom>> newRoom; Brought<Loud> newLoud;
    bool warmOn = false; int at = 0;
    float work[kStages] = {}, tell[2 + kStages] = {}; double pIn = 0, pOut = 0; int cntS = 0; uint32_t sq = 0;

    explicit Strip(RenderContext& cx) : gdb::Bus(cx) {
        const auto k = [&](double s) { return std::exp(-1 / (s * sr)); };
        step = 1 - std::exp(-kCt / (.015 * sr)); aF = k(.0008); rF = k(.06); rG = k(.04); aC = k(.004); rC = k(.09); rS = k(.9); rA = k(.25); rE = k(.25); dcA = std::exp(-kTau * 8 / sr);
    }
    static int jobOf(const std::string& s) { return s == "vocal" ? Vocal : s == "master" ? Master : Drums; }
    void ready() override { Bus::ready(); take(); }
    void set(const JValue& np) override { Bus::set(np); take(); }
    std::unique_ptr<inst::SpaceRoom> makeRoom() const { auto r = std::make_unique<inst::SpaceRoom>(); r->prepare(sr); return r; }
    std::unique_ptr<Loud> makeLoud() const {
        auto n = std::make_unique<Loud>(); n->lim = std::make_unique<mlim::Core>(sr, false);
        for (auto* x : {&n->a, &n->b, &n->c}) x->assign(kCt, 0.f);
        for (auto& d : n->dry) d.assign((size_t)std::max(1, n->lim->delay), 0.f);
        return n;
    }
    void bring(const JValue& np) override {   // what another job needs, before the sound thread asks for it
        Bus::bring(np); const JValue& j = np["job"]; if (j.t != JValue::String) return;
        if (jobOf(j.s) == Vocal) newRoom.bring([&] { return std::make_unique<std::unique_ptr<inst::SpaceRoom>>(makeRoom()); });
        if (jobOf(j.s) == Master) newLoud.bring([&] { return makeLoud(); });
    }
    void setNum(int i, double x) override { Bus::setNum(i, x); }   // (it calls set() with nothing new)
    int lookAhead() const override { return job == Master && lim ? lim->delay : 0; }
    double at100(const char* k) const { const double x = p.nnNum(k, 0) / 100; return x == x ? std::max(-1., std::min(1., x)) : 0; }
    void take() {
        const int was = job; job = jobOf(p.at("job").str());
        if (job == Drums) return;
        for (int i = 0; i < kStages; i++) t[i] = at100(kKey[job][i]);
        mixT = std::min(1., std::max(0., p.nnNum("mix", 100) / 100)); outT = std::exp(std::min(12., std::max(-12., p.nnNum("out", 0))) * kDb);
        if (job == Vocal && !room) { if (auto* n = newRoom.take()) room = std::move(*n); else room = makeRoom(); }
        if (job == Master && !lim) { std::unique_ptr<Loud> own; Loud* n = newLoud.take(); if (!n) { own = makeLoud(); n = own.get(); } lim = std::move(n->lim); a.swap(n->a); b.swap(n->b); c.swap(n->c); for (int i = 0; i < 2; i++) dry[i].swap(n->dry[i]); }
        if (!begun || was != job) { begun = true; for (int i = 0; i < kStages; i++) v[i] = v0[i] = t[i]; mixV = mixT; outV = outT; shape(); }
    }
    void shape() {   // the filters where the dials stand
        if (job == Vocal) {
            cut.set(30 * std::pow(130 / 30., v[0]), .7071, sr); ess.set(5500, .7071, sr); body.set(220, .8, sr); air.set(9000, .6, sr);
        } else { body.set(900, .5, sr); lowS.set(90, .7071, sr); mono.set(120, .7071, sr); side.set(250, .7071, sr); }
    }
    void process(const float* L, const float* R0, float* oL, float* oR, int n) override {
        if (job == Drums) { Bus::process(L, R0, oL, oR, n); return; }
        monoOut = false;
        const float* R = (monoIn || !R0) ? L : R0;
        for (int i = 0; i < n;) {
            if (at == 0) {   // every 32 samples, counted by the sound itself
                for (int s = 0; s < kStages; s++) { v0[s] = v[s]; v[s] += (t[s] - v[s]) * step; if (std::fabs(v[s] - t[s]) < 1e-5) v[s] = t[s]; }
                mixV += (mixT - mixV) * step; outV += (outT - outV) * step; if (std::fabs(mixV - mixT) < 1e-5) mixV = mixT; if (std::fabs(outV - outT) < 1e-5) outV = outT;
                shape(); for (Svf* f : {&cut, &ess, &essAll, &body, &air, &lowS, &side, &mono}) f->tidy();
            }
            const int m = std::min(n - i, kCt - at);
            for (int k = 0; k < m; k++) { pIn = std::max(pIn, (double)std::max(std::fabs(L[i + k]), std::fabs(R[i + k]))); }
            if (job == Vocal) vocal(L + i, R + i, oL + i, oR + i, m); else master(L + i, R + i, oL + i, oR + i, m);
            for (int k = 0; k < m; k++) pOut = std::max(pOut, (double)std::max(std::fabs(oL[i + k]), std::fabs(oR[i + k])));
            i += m; at = (at + m) % kCt;
        }
        if ((cntS += n) >= 1024) { cntS = 0; tell[0] = (float)pIn; tell[1] = (float)pOut; for (int s = 0; s < kStages; s++) { tell[2 + s] = work[s]; work[s] = 0; } pIn = pOut = 0; sq++; }
    }
    double now(int s, int i) const { return v0[s] + (v[s] - v0[s]) * (at + i + 1) / kCt; }   // between two readings
    void says(int s, double x) { if (std::fabs(x) > std::fabs(work[s])) work[s] = (float)x; }
    // one level follower with a quick and a slow way back; `y` in dB taken
    double squeeze(double lv, double thr, double ratio, double att, double slowly) {
        const double g = gdb::red(lv, thr, ratio, 10);
        cy = g > cy ? att * cy + (1 - att) * g : rC * cy + (1 - rC) * g;
        cs = cy > cs ? .9998 * cs + .0002 * cy : slowly * cs + (1 - slowly) * cy;
        return std::max(cy, cs);
    }
    static double back(double thr, double ratio, double at) { return .85 * gdb::red(at, thr, ratio, 10); }   // what it takes from a sound of `at` dB, nearly all given back

    void vocal(const float* L, const float* R, float* oL, float* oR, int n) {
        float send[kCt * 1] = {}, ret[kCt] = {}, wl[kCt], wr[kCt];
        const double cl = v[0], es = v[1], ev = v[2], bd = std::exp(v[3] * 6 * kDb) - 1, ai = std::exp(v[4] * 10 * kDb) - 1, sp = v[5];
        const double thr = -14 - 18 * ev, ratio = 1 + 3.2 * ev, up = ev > 0 ? back(thr, ratio, -18) : 0;
        for (int i = 0; i < n; i++) {
            double x[2] = {L[i], R[i]};
            const double hard = std::max(std::fabs(x[0]), std::fabs(x[1]));
            if (cl > 0) {
                const double w = std::min(1., cl * 10);
                for (int q = 0; q < 2; q++) { cut.tick(q, x[q]); x[q] += w * (cut.hp(x[q]) - x[q]); }
                fastE = hard > fastE ? aF * fastE + (1 - aF) * hard : rG * fastE + (1 - rG) * hard;
                const double under = std::max(0., -46 + 8 * cl - dbOf(fastE)), want = std::min(14 * cl, under * .8);
                gate += (want - gate) * (want < gate ? .004 : .0004); says(0, -gate);
                const double g = std::exp(-gate * kDb); x[0] *= g; x[1] *= g;
            } else gate = 0;
            if (es > 0) {   // the hiss is what is loud over 5.5 kHz while the rest is not
                double hi[2]; for (int q = 0; q < 2; q++) { ess.tick(q, x[q]); hi[q] = ess.hp(x[q]); }
                const double h = std::max(std::fabs(hi[0]), std::fabs(hi[1])), all = std::max(std::fabs(x[0]), std::fabs(x[1]));
                env = h > env ? aF * env + (1 - aF) * h : rF * env + (1 - rF) * h; allE = all > allE ? aF * allE + (1 - aF) * all : rA * allE + (1 - rA) * all;
                const double over = allE > 1e-4 ? dbOf(env) - dbOf(allE) + 6 + 14 * es : 0, want = std::min(16 * es, std::max(0., over) * .75);
                tame += (want - tame) * (want > tame ? .02 : .002); says(1, -tame);
                const double g = std::exp(-tame * kDb) - 1; for (int q = 0; q < 2; q++) x[q] += g * hi[q];
            } else tame = 0;
            if (ev > 0) { const double y = squeeze(dbOf(std::max(std::fabs(x[0]), std::fabs(x[1]))), thr, ratio, aC, rE); says(2, -y); const double g = std::exp((up - y) * kDb); x[0] *= g; x[1] *= g; } else cy = cs = 0;
            if (bd != 0) for (int q = 0; q < 2; q++) { body.tick(q, x[q]); x[q] += bd * body.k * body.bp; }
            if (ai != 0) for (int q = 0; q < 2; q++) { air.tick(q, x[q]); x[q] += ai * air.hp(x[q]); }
            const double rm = now(5, i); wl[i] = (float)x[0]; wr[i] = (float)x[1]; send[i] = (float)((x[0] + x[1]) * std::min(1., rm * 10)); ret[i] = (float)(rm * rm * 1.6);
        }
        if (sp > 0 || v0[5] > 0 || room->ringing()) { float before[kCt]; std::memcpy(before, wl, sizeof(float) * (size_t)n); hall(send, ret, wl, wr, n); double d = 0; for (int i = 0; i < n; i++) d = std::max(d, (double)std::fabs(wl[i] - before[i])); says(5, d); }
        for (int i = 0; i < n; i++) { oL[i] = (float)((L[i] + mixV * (wl[i] - L[i])) * outV); oR[i] = (float)((R[i] + mixV * (wr[i] - R[i])) * outV); }
    }
    void hall(const float* send, const float* ret, float* L, float* R, int n) {
        double s[kCt], r[kCt]; for (int i = 0; i < n; i++) { s[i] = send[i]; r[i] = ret[i]; }
        room->process(s, r, L, R, n);
    }
    static double curve(double u) { return std::tanh(u + .18) - .17808086811733018; }
    static double sum(double u) { const double q = std::fabs(u + .18); return q + std::log1p(std::exp(-2 * q)) - .6931471805599453 - .17808086811733018 * u; }
    double warm(int q, double u) {   // the curve without its mirror tones: the slope of its sum, then the top it loses given back
        const double F = sum(u), d = u - wx[q], y = std::fabs(d) > 1e-4 ? (F - wF[q]) / d : curve(.5 * (u + wx[q])); wx[q] = u; wF[q] = F;
        wy[q] = 1.9 * y - .9 * wy[q]; const double o = wy[q] - dcx[q] + dcA * dcy[q]; dcx[q] = wy[q]; dcy[q] = o; return o;
    }
    void master(const float* L, const float* R, float* oL, float* oR, int n) {
        const double lw = v[0], tl = v[1], gu = v[2], wa = v[3], wi = v[4], ld = v[5];
        const double lg = std::exp(lw * 3 * kDb) - 1, down = std::exp(-tl * 4.5 * kDb), top = std::exp(tl * 4.5 * kDb), thr = -12 - 14 * gu, ratio = 1 + 1.6 * gu, up = gu > 0 ? back(thr, ratio, -14) : 0;
        const double wg = std::exp(wi * 6 * kDb) - 1, gain = std::exp(ld * 12 * kDb), ce = ld > 0 ? .8912509381337456 : 16;
        for (int i = 0; i < n; i++) {
            double x[2] = {L[i], R[i]};
            if (lw > 0) {
                const double m = .5 * (x[0] + x[1]), sd = .5 * (x[0] - x[1]); mono.tick(0, sd);
                const double sn = sd + std::min(1., lw * 2) * (mono.hp(sd) - sd); x[0] = m + sn; x[1] = m - sn;
                for (int q = 0; q < 2; q++) { lowS.tick(q, x[q]); x[q] += lg * lowS.lp; } says(0, 1);
            }
            if (tl != 0) for (int q = 0; q < 2; q++) { body.tick(q, x[q]); const double low = body.lp + .5 * body.k * body.bp; x[q] = low * down + (x[q] - low) * top; }
            if (gu > 0) { const double y = squeeze(dbOf(std::max(std::fabs(x[0]), std::fabs(x[1]))), thr, ratio, .99792, rS); says(2, -y); const double g = std::exp((up - y) * kDb); x[0] *= g; x[1] *= g; } else cy = cs = 0;
            if (wa > 0 || v0[3] > 0) { const double wn = now(3, i), k = .5 + 2.2 * wn, kn = 1 / (k * .96828), ww = std::min(1., wn * 5); for (int q = 0; q < 2; q++) { if (!warmOn) { wx[q] = k * x[q]; wF[q] = sum(wx[q]); wy[q] = dcx[q] = curve(wx[q]); dcy[q] = wy[q]; }
                const double y = warm(q, k * x[q]) * kn; says(3, y - x[q]); x[q] += ww * (y - x[q]); } warmOn = true; } else warmOn = false;
            if (wi > 0) { const double sd = .5 * (x[0] - x[1]); side.tick(0, sd); const double add = wg * side.hp(sd); x[0] += add; x[1] -= add; says(4, 2 * add); }
            a[(size_t)i] = (float)(x[0] * gain); b[(size_t)i] = (float)(x[1] * gain); c[(size_t)i] = (float)ce;
        }
        mlim::Set s; s.style(1, -.6); s.tp = true;
        const float* in[2] = {a.data(), b.data()}; float* y[2] = {oL, oR}; float kl[kCt], kr[kCt];
        for (int i = 0; i < n; i++) { std::swap(kl[i] = L[i], dry[0][dAt]); std::swap(kr[i] = R[i], dry[1][dAt]); dAt = (dAt + 1) % dry[0].size(); }
        lim->run(s, in, c.data(), y, n);
        says(5, lim->work.level + (ld > 0 ? lim->work.ceil : 0)); lim->work = mlim::Work();
        for (int i = 0; i < n; i++) { oL[i] = (float)((kl[i] + mixV * (oL[i] - kl[i])) * outV); oR[i] = (float)((kr[i] + mixV * (oR[i] - kr[i])) * outV); }
    }
    int drRead(float* o, uint32_t& s) const override { if (job == Drums) return Bus::drRead(o, s); s = sq; std::memcpy(o, tell, sizeof tell); return 2 + kStages; }
};
}  // namespace strip
}  // namespace al
