// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Drive as a guitar or bass amplifier (30 Dec 2026; amp_voices.h has the five amps and four cabinets as numbers).
//   lows held back > one to three valves > Low, Middle, High > the last valve, which gives way under a loud note > cabinet and microphone
// The valves are the Drive's Tube curve (sat_curves.h) with its antiderivative, at twice the sample rate, each a little off centre; the
// coupling between two of them takes the offset out again. The cabinet is six filters, no recording: light, no delay to report. A sound
// that is the same on both sides, a guitar on one wire, is worked out once.
#pragma once
#include <cmath>
#include <cstring>
#include "amp_voices.h"
#include "dev_sat.h"

namespace al {
namespace amp {

struct Amp : Processor {
    bool ownGain() const override { return true; }
    const double sr;
    struct Side {
        sat::Bq pre[2], tone[kTone], cab[kCab]; sat::Ad ad[4]; flt::Half up, down, dry;
        double lo[3] = {0, 0, 0}, dull[3] = {0, 0, 0}, dc = 0;   // the couplings: a high pass and a low pass of one pole each
        void flushAll() {
            for (auto& q : pre) q.flushAll();
            for (auto& q : tone) q.flushAll();
            for (auto& q : cab) q.flushAll();
            for (double& v : lo) v = sat::fl(v);
            for (double& v : dull) v = sat::fl(v);
            dc = sat::fl(dc); up.flushAll(); down.flushAll(); dry.flushAll();
        }
    } s[2];
    struct G { double t = 0, c = 0; void step(double a) { c += (t - c) * a; } };
    G gain, low, mid, high, mic, level, mix, out;
    int amp = 0, cabin = 0, wantAmp = 0, wantCab = 0, os = 2; bool first = true, dirty = true, one = true;
    double a = 0, slow = 0, pull = 0, cAtt = 0, cRel = 0, turn = 1; int cnt = 0; double tuned[4] = {-1, -1, -1, -1};
    Coef cPre[2], cTone[kTone], cCab[kCab]; double kLo = 0, kDull = 0, kDc = 0, bias = 0, rest = 0;
    static constexpr double kLift = 7.4;   // the plain curve is this much louder than what goes in at Output 0, and a new Drive takes it off there: so does an amp
    explicit Amp(RenderContext& c) : sr(c.sampleRate) { p.room(); a = 1 - std::exp(-1 / (sr * .008)); slow = 1 - std::exp(-1 / (sr * .025)); cAtt = 1 - std::exp(-1 / (sr * .008)); cRel = 1 - std::exp(-1 / (sr * .14)); }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    double dial(const char* k, double d) const { return std::min(100., std::max(0., p.nnNum(k, d))); }
    void targets() {
        const JValue& q = p.at("_sq");
        const int os0 = os; os = q.t == JValue::String && (q.s == "classic" || q.s == "eco") ? 1 : 2;
        wantAmp = std::max(0, ampOf(p.at("amp").str())); wantCab = cabOf(p.at("cab").str(), wantAmp);
        if (first) { amp = wantAmp; cabin = wantCab; }
        if (first || os != os0) voiced();
        aim();
        low.t = dial("low", 50); mid.t = dial("mid", 50); high.t = dial("high", 50); mic.t = dial("mic", 45);
        mix.t = dial("mix", 100) / 100; out.t = std::exp(std::min(24., std::max(-24., p.nnNum("out", 0))) * sat::DBG) * sat::ogGain(p);
        if (first) { for (G* g : {&gain, &low, &mid, &high, &mic, &level, &mix, &out}) g->c = g->t; first = false; tune(); }
    }
    void aim() {   // what the Drive dial means in the amp that plays
        const Voice& v = voice(amp); const double d = dial("drive", 30);
        gain.t = std::pow(10., (v.from + (v.to - v.from) * d / 100) / 20 / v.valves);   // the valves share it
        level.t = std::pow(10., (loudness(v, d) + kLift) / 20);
    }
    void voiced() {   // another amp, or another rate: everything starts from rest
        const Voice& v = voice(amp); const double r = sr * os;
        for (auto& q : s) q = Side();
        cPre[0] = filter(HighPass, v.tight, .7, 0, sr); cPre[1] = filter(LowShelf, 250, .6, -v.soft, sr);
        kLo = 1 - std::exp(-2 * sat::PI * 35 / r); kDull = 1 - std::exp(-2 * sat::PI * std::min(v.top, r * .4) / r); kDc = 1 - std::exp(-2 * sat::PI * 8 / r);
        bias = v.lean; rest = sat::fN(0, bias); pull = 0;
        for (auto& q : s) for (int k = 0; k < 4; k++) { q.ad[k].x = k < v.valves ? (k & 1 ? -bias : bias) : 0; q.ad[k].F = sat::FN(0, q.ad[k].x); }
        for (double& t : tuned) t = -1;
    }
    void tune() {
        const double now[4] = {low.c, mid.c, high.c, mic.c}; bool same = true;
        for (int i = 0; i < 4; i++) same &= std::fabs(now[i] - tuned[i]) < 1e-3;
        if (same) return;
        for (int i = 0; i < 4; i++) tuned[i] = now[i];
        tone(voice(amp), low.c, mid.c, high.c, sr * os, cTone);
        if (cabin >= 0) cab(cabinet(cabin), mic.c, sr, cCab);
    }
    // one step through the valves, at the high rate
    double valves(Side& q, double x, int n, double g, double power) {
        double y = x;
        for (int k = 0; k < n; k++) {
            const double b = k & 1 ? -bias : bias;   // every other valve leans the other way, as they turn the sound over
            y = q.ad[k].tick(0, y * g + b) - (k & 1 ? -rest : rest);
            q.lo[k] += kLo * (y - q.lo[k]); y -= q.lo[k];
            q.dull[k] += kDull * (y - q.dull[k]); y = q.dull[k];
        }
        for (int k = 0; k < kTone; k++) y = q.tone[k].run(cTone[k].c, y);
        const double push = y * power; const double e = std::fabs(push); if (e > loud) loud = e;
        y = q.ad[3].tick(0, push);
        q.dc += kDc * (y - q.dc);
        return y - q.dc;
    }
    double loud = 0;
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty) { targets(); dirty = false; }
        const bool same = !R || std::memcmp(L, R, (size_t)n * sizeof(float)) == 0;
        if (!same && one) { s[1] = s[0]; one = false; }   // the sides part: the other one goes on from the same state
        else if (same && !one && std::fabs(s[0].dull[0] - s[1].dull[0]) < 1e-9 && std::fabs(s[0].cab[0].z1 - s[1].cab[0].z1) < 1e-9 && std::fabs(s[0].tone[0].z1 - s[1].tone[0].z1) < 1e-9) one = true;
        const int sides = one ? 1 : 2; const double fade = 1 / (.006 * sr);
        for (int i = 0; i < n; i++) {
            if (wantAmp != amp || wantCab != cabin) {   // another amp: down, change, up again
                if ((turn -= fade) <= 0) { turn = 0; amp = wantAmp; cabin = wantCab; voiced(); aim(); gain.c = gain.t; level.c = level.t; tune(); }
            } else if (turn < 1) turn = std::min(1., turn + fade);
            const Voice& v = voice(amp);
            for (G* g : {&gain, &level, &mix, &out}) g->step(a);
            for (G* g : {&low, &mid, &high, &mic}) g->step(slow);
            if ((cnt++ & 15) == 0) tune();
            const double power = v.power * 1.6 / (1 + v.sag * pull); loud = 0;
            const float in[2] = {L[i], R ? R[i] : L[i]};
            for (int k = 0; k < sides; k++) {
                Side& q = s[k]; const double x = in[k];
                double y = q.pre[1].run(cPre[1].c, q.pre[0].run(cPre[0].c, x)), dry = x;
                if (const double e = std::fabs(y); e > drWin) drWin = e;
                if (os == 2) {
                    double u0, u1; q.up.up(y, u0, u1);
                    u0 = valves(q, u0, v.valves, gain.c, power); u1 = valves(q, u1, v.valves, gain.c, power);
                    y = q.down.down(u0, u1); dry = q.dry.a1.tick(q.dry.a0.tick(dry));
                } else y = valves(q, y, v.valves, gain.c, power);
                if (cabin >= 0) for (int f = 0; f < kCab; f++) y = q.cab[f].run(cCab[f].c, y);
                y = (dry * (1 - mix.c) + y * level.c * turn * mix.c) * out.c;
                (k ? oR : oL)[i] = (float)y;
            }
            if (one) oR[i] = oL[i];
            pull += (loud - pull) * (loud > pull ? cAtt : cRel);
        }
        if ((drCnt += n) >= 512) { drCnt = 0; drPk = std::isfinite(drWin) ? drWin : 0; drWin = 0; drSeq++; }
        if (n && (!std::isfinite(oL[n - 1]) || !std::isfinite(oR[n - 1]))) { voiced(); tune(); for (int i = 0; i < n; i++) oL[i] = oR[i] = 0; }
    }
    void flushTiny() override { for (auto& q : s) q.flushAll(); pull = sat::fl(pull); }
    std::vector<std::pair<std::string, double>> meters() const override { return {{"amp", (double)amp}, {"sides", one ? 1. : 2.}}; }
    // for the picture and the Mixer: how hard the first valve is pushed, the Mix, and the peak that goes in
    double drWin = 0, drPk = 0; int drCnt = 0; uint32_t drSeq = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = drSeq; o[0] = (float)(drPk * gain.c); o[1] = (float)mix.c; o[2] = (float)drPk; return 3; }
};

// The device: the plain curve, or an amp when one is chosen
struct Drive : Processor {
    bool ownGain() const override { return true; }
    sat::Core curve; Amp amp; bool amped = false, was = false, first = true;
    explicit Drive(RenderContext& c) : curve(c, true), amp(c), step(1 / (.02 * c.sampleRate)) {}
    // made with its settings (Processor::init only stores them): the ones inside get them here, before the first block
    void ready() override { const JValue all = p.v; set(all); pv = 0; }
    void set(const JValue& np) override {
        Processor::set(np); amped = ampOf(p.at("amp").str()) >= 0;
        curve.set(np); amp.set(np);
        if (first) { was = amped; first = false; }
    }
    // a dial turned while it plays comes as one number at its place (param_table.h): the two inside hold the same settings in the same order
    void setNum(int idx, double v) override { Processor::setNum(idx, v); curve.setNum(idx, v); amp.setNum(idx, v); }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        Processor &now = amped ? (Processor&)amp : curve, &old = amped ? (Processor&)curve : amp;
        if (amped != was) { was = amped; over = 1 - over; }   // from the one to the other in 20 ms, both of them playing
        for (int at = 0; at < n;) {
            if (over >= 1) { now.process(L + at, R ? R + at : nullptr, oL + at, oR + at, n - at); return; }
            float a[128], b[128], x[128], y[128];
            const int m = std::min(n - at, 128);
            for (int i = 0; i < m; i++) { x[i] = L[at + i]; y[i] = R ? R[at + i] : L[at + i]; }
            old.process(x, y, a, b, m); now.process(x, y, oL + at, oR + at, m);
            for (int i = 0; i < m; i++) {
                over = std::min(1., over + step); const float g = (float)(over * over * (3 - 2 * over));
                oL[at + i] = a[i] + (oL[at + i] - a[i]) * g; oR[at + i] = b[i] + (oR[at + i] - b[i]) * g;
            }
            at += m;
        }
    }
    double over = 1, step;
    void flushTiny() override { curve.flushTiny(); amp.flushTiny(); }
    std::vector<std::pair<std::string, double>> meters() const override { return amped ? amp.meters() : curve.meters(); }
    int drRead(float* o, uint32_t& seq) const override { return amped ? amp.drRead(o, seq) : curve.drRead(o, seq); }
};

}  // namespace amp
}  // namespace al
