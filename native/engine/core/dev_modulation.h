// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The modulation and time family of the web engine's worklets, ported statement by statement (task NB-N3c):
//   chorus -> 'al-chorus' (Cho), imager -> 'al-imager' (Img with Sp4), vocoder -> 'al-voc' (Voc)
// Source: WLSRC in index.html (v0.230, the same text as v0.229). Same rules as dev_dynamics.h: JavaScript numbers
// are doubles, Float32Array elements are floats, the JavaScript order of operations, no fused multiply-add.
// flushTiny() lists what the bundle's dnFlush reaches: own numbers, plain number arrays and Float64Arrays up to
// 64 long (nested up to 5 levels); not Float32Arrays and not longer arrays (FSh's 126-long buffers are not reached).
#pragma once
#include <array>
#include <string>
#include <vector>
#include "device.h"
#include "kglide.h"
#include "dev_rotary.h"
#include "../../dsp/al_fracdelay.h"
#include "../../dsp/al_osc.h"

namespace al {
namespace mod {
using namespace js;

// ---------- chorus / flanger / ensemble ----------
// the app's SDIV (index.html): a Rate sync note length in beats; 0 = free
inline double cho_sdiv(const std::string& s) {
    static const struct { const char* k; double b; } T[] = {{"1/32", .125}, {"1/16", .25}, {"1/16 dotted", .375}, {"1/8 triplet", 1.0 / 3}, {"1/8", .5},
        {"1/8 dotted", .75}, {"1/4 triplet", 2.0 / 3}, {"1/4", 1}, {"1/4 dotted", 1.5}, {"1/2", 2}, {"1 bar", 4}, {"2 bars", 8}, {"4 bars", 16}};
    for (const auto& t : T) if (s == t.k) return t.b;
    return 0;
}
// task SE1 (23 Dec 2026): written again for the native engine; the settings, the modes and the modulation are the old
// ones, sample for sample in time. What changed:
//   - the delay is read with dsp::fracRead (a 12-tap windowed sinc) in place of a straight line between two samples,
//     which dulled the treble as the delay swept (5 dB at 15 kHz half way between two samples);
//   - Delay, Depth and Feedback glide (20 ms) and so does Width, so a knob or a lane no longer steps the delay time;
//   - the sine of each voice comes from one turning pointer per sample (no sine call per voice and channel), the phases
//     wrap without a division: about a quarter of the processor time;
//   - the lines are sized for the sample rate (8192 frames were 43 ms at 192 kHz, under the 30 ms Delay plus its swing
//     only just) and a mode with fewer voices clears the lines it leaves.
struct Cho : Processor {
    double sr;
    int M = 8192, mask = 8191;
    std::vector<float> ln[4][2];
    int w = 0, lastV = 0;
    double ph = 0, ph2 = 0, fbv[4][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}}, hp[2] = {0, 0}, lp[2] = {0, 0}, c = 0;
    KGlide kgM, kgB, kgR, kgF, kgW;   // Mix (10 ms); Delay, its swing, Feedback, Width (20 ms)
    RenderContext& cx;   // task NB (GEM's Chorus note, 8 Dec): Rate sync follows the song's tempo
    const dsp::FracKernel& K;
    Rotary turn; bool turning = false;
    explicit Cho(RenderContext& ctx) : sr(ctx.sampleRate), cx(ctx), K(dsp::FracKernel::get()), turn(ctx.sampleRate) {
        while (M < (int)(sr * .09) + 64) M <<= 1;   // Delay up to 30 ms plus its swing, with room for the read
        mask = M - 1;
        for (auto& v : ln) for (auto& x : v) x.assign(M, 0.f);
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        const std::string mode = p.orStr("mode", "chorus");
        if (mode == "rotary") {
            if (!turning) { turning = true; turn.rest(); }
            auto pc = [&](const char* k, double d) { return std::min(100., std::max(0., p.nnNum(k, d))); };
            turn.run(L, R, oL, oR, n, pc("spin", 0), pc("warm", 20), pc("width", 80), pc("mix", 50) / 100);
            return;
        }
        turning = false;
        const bool fl = mode == "flanger", ens = mode == "ensemble", dim = mode == "dimension";
        const int V = fl ? 1 : ens ? 3 : dim ? 4 : 2;
        if (V != lastV) {   // the lines a mode did not write hold sound from before: silence, not an old echo
            for (int v = lastV ? std::min(V, lastV) : 4; v < 4; v++) for (int ch = 0; ch < 2; ch++) { std::fill(ln[v][ch].begin(), ln[v][ch].end(), 0.f); fbv[v][ch] = 0; }
            lastV = V;
        }
        // task NB (GEM's Chorus note, 8 Dec): a Rate sync other than 'free' sets the rate from the note length and the
        // song's tempo (the page's 1/(SDIV[sync]*60/bpm)), so the synced presets lock to the beat in 421Thalamus too
        const double syb = cho_sdiv(p.orStr("sync", "free")), cbpm = double(cx.bpm) > 1 ? double(cx.bpm) : 120;
        const double rate = syb > 0 ? cbpm / 60 / syb : std::max(.01, p.orNum("rate", .6)), dph = rate / sr, dm = std::max(0.0, p.orNum("depth", 0)) / 100,
                     bdT = std::max(.3, p.orNum("delay", 8)), fbT = p.orNum("fb", 0) / 100 * (fl ? 1 : .5),
                     widT = std::max(0.0, std::min(1.0, p.nnNum("width", 80) / 100)), mixT = p.nnNum("mix", 50) / 100,   // task NB knob glides
                     hpc = 1 - js::exp(-TAU * p.orNum("lowcut", 20) / sr),
                     lpc = 1 - js::exp(-TAU * std::min(sr * .45, p.orNum("highcut", 20000)) / sr);
        const bool tri = p.is("shape", "triangle");
        static const double OE[4] = {0, 1.0 / 3, 2.0 / 3, 0}, OD[4] = {0, .25, .5, .75}, OF[4] = {0, 0, 0, 0}, OC[4] = {0, .5, 0, 0};
        const double* off = ens ? OE : dim ? OD : fl ? OF : OC;
        const double rangeT = fl ? std::min(bdT * .92, bdT * dm) : dim ? bdT * .18 * dm : std::min(bdT * .9, dm * std::min(bdT * .6, 8.0));
        kgM.rate(sr); kgB.rate(sr, 20); kgR.rate(sr, 20); kgF.rate(sr, 20); kgW.rate(sr, 20);
        // the two pointers: (sin, cos) of the phases now, turned by the step every sample (set again each block, so they never drift)
        const double rs = js::sin(TAU * dph), rc = js::cos(TAU * dph), rs2 = js::sin(TAU * dph * .37), rc2 = js::cos(TAU * dph * .37);
        double S = js::sin(TAU * ph), C = js::cos(TAU * ph), S2 = js::sin(TAU * ph2), C2 = js::cos(TAU * ph2);
        // each voice's place on the circle: sin(a + b) = sin a cos b + cos a sin b
        double vc[4], vs[4];
        for (int v = 0; v < V; v++) { vc[v] = js::cos(TAU * off[v]); vs[v] = js::sin(TAU * off[v]); }
        double wc = 1, wsn = 0, wLast = -1;
        const double norm = fl ? 1 : 1 / std::sqrt((double)V), msr = sr / 1000, dMax = (double)(M - 16);
        for (int i = 0; i < n; i++) {
            const double mix = kgM.step(mixT), bd = kgB.step(bdT), range = kgR.step(rangeT), fb = kgF.step(fbT), wid = kgW.step(widT);
            ph += dph; if (ph >= 1) ph -= 1;
            ph2 += dph * .37; if (ph2 >= 1) ph2 -= 1;
            { const double t = S * rc + C * rs; C = C * rc - S * rs; S = t; }
            { const double t = S2 * rc2 + C2 * rs2; C2 = C2 * rc2 - S2 * rs2; S2 = t; }
            if (wid != wLast) { wLast = wid; wc = js::cos(TAU * wid * .5); wsn = js::sin(TAU * wid * .5); }
            const double ins[2] = {(double)L[i], (double)R[i]};
            double o[2] = {0, 0};
            for (int v = 0; v < V; v++) {
                const double sv = S * vc[v] + C * vs[v], cv = C * vc[v] - S * vs[v];   // this voice's sine and cosine, left
                const double s2 = ens ? S2 * vc[v] + C2 * vs[v] : 0;
                for (int ch = 0; ch < 2; ch++) {
                    double s;
                    if (tri) {
                        double pp = ph + off[v] + (ch ? wid * .5 : 0) + .25; pp -= (double)(int)pp;
                        s = 1 - 4 * std::fabs(pp - .5);
                    } else s = ch ? sv * wc + cv * wsn : sv;
                    double d = (bd + range * (s * .75 + s2 * .25)) * msr;
                    if (d > dMax) d = dMax;
                    float* l = ln[v][ch].data();
                    const double in = ins[ch] + fbv[v][ch] * fb;
                    l[w] = (in < 1e-20 && in > -1e-20) ? 0.f : (float)in;   // written first: the newest sample is this one
                    const double y = dsp::fracRead(K, l, mask, w, d);
                    fbv[v][ch] = y;
                    o[ch] += y * norm;
                }
            }
            for (int ch = 0; ch < 2; ch++) {
                hp[ch] += hpc * (o[ch] - hp[ch]);
                double y = o[ch] - hp[ch];
                lp[ch] += lpc * (y - lp[ch]);
                y = lp[ch];
                (ch ? oR : oL)[i] = f32(ins[ch] * (1 - mix * .5) + y * mix);
            }
            w = (w + 1) & mask;
        }
        c += n;
        if (c >= 1024) c = 0;
    }
    std::vector<std::pair<std::string, double>> meters() const override { return {{"ph", ph}}; }
    // the rotary speaker's picture: where the horn and the drum stand, how fast the horn turns, how loud it is
    int drRead(float* o, uint32_t& seq) const override {
        if (!turning) return 0;
        seq = turn.seq; o[0] = (float)turn.ph; o[1] = (float)turn.pd; o[2] = (float)turn.vh; o[3] = turn.told; o[4] = (float)turn.vd;
        return 5;
    }
    void flushTiny() override {
        turn.tiny();
        z(ph); z(ph2); z(c);
        for (auto& a : fbv) { z(a[0]); z(a[1]); }
        z(hp[0]); z(hp[1]); z(lp[0]); z(lp[1]);
    }
};

// ---------- stereo imager: 4-band LR4, per-band width ----------
struct Sp4 {
    struct K { double b0, b1, b2, a1, a2; };
    double z[8][2] = {};
    double lo = 0, hi = 0;
    static K coef(bool t, double f, double sr) {
        const double w = TAU * f / sr, c = js::cos(w), s = js::sin(w), al = s / (2 * .70710678), a0 = 1 + al;
        K k;
        if (t) { k.b0 = (1 + c) / 2 / a0; k.b1 = -(1 + c) / a0; k.b2 = (1 + c) / 2 / a0; }
        else { k.b0 = (1 - c) / 2 / a0; k.b1 = (1 - c) / a0; k.b2 = (1 - c) / 2 / a0; }
        k.a1 = -2 * c / a0;
        k.a2 = (1 - al) / a0;
        return k;
    }
    static double bq(const K& k, double x, double* zz) {
        const double y = k.b0 * x + zz[0];
        zz[0] = k.b1 * x - k.a1 * y + zz[1];
        zz[1] = k.b2 * x - k.a2 * y;
        return y;
    }
    void run(int ch, double x, const K& kl, const K& kh) {
        const int o = ch * 4;
        lo = bq(kl, bq(kl, x, z[o]), z[o + 1]);
        hi = bq(kh, bq(kh, x, z[o + 2]), z[o + 3]);
    }
    double ap(int ch, double x, const K& kl, const K& kh) { run(ch, x, kl, kh); return lo + hi; }
    void flush() { for (auto& a : z) { Processor::z(a[0]); Processor::z(a[1]); } Processor::z(lo); Processor::z(hi); }
};

struct Img : Processor {
    double sr;
    Sp4 s2, s1, s3, a3[2], a1[2];
    bool haveK = false;
    int xp = -1;
    Sp4::K l1, h1, l2, h2, l3, h3;
    double xf[3] = {120, 1000, 6000}, xl[3] = {NAN, NAN, NAN};
    bool xSettled() const { for (int b = 0; b < 3; b++) if (!(xl[b] != xl[b]) && !kgF[b].settled(xl[b])) return false; return true; }
    void xStep() {
        double f[3];
        for (int b = 0; b < 3; b++) {
            kgF[b].rate(sr / 16, 20);
            if (xl[b] != xl[b]) f[b] = xf[b];
            else { const double v = kgF[b].step(xl[b]); f[b] = kgF[b].settled(xl[b]) ? xf[b] : std::exp(v); }
        }
        l1 = Sp4::coef(false, f[0], sr); h1 = Sp4::coef(true, f[0], sr);
        l2 = Sp4::coef(false, f[1], sr); h2 = Sp4::coef(true, f[1], sr);
        l3 = Sp4::coef(false, f[2], sr); h3 = Sp4::coef(true, f[2], sr);
        haveK = true;
    }
    double w[4] = {0, 0, 0, 0}, bl[4] = {0, 0, 0, 0}, br[4] = {0, 0, 0, 0};
    KGlide kgM, kgS, kgO, kgW[4], kgF[3];   // task NB knob glides: mg, sg, out, w1-w4 per sample; x1-x3 per block
    explicit Img(RenderContext& ctx) : sr(ctx.sampleRate) {}
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        // task NB knob glides: the crossovers glide in log frequency (about 20 ms, the coefficients worked out again every 16 frames while they move)
        if (xp != pv || !haveK) {
            xp = pv;
            xf[0] = js::max(30, p.orNum("x1", 120)); xf[1] = js::max(xf[0] * 1.3, p.orNum("x2", 1000)); xf[2] = js::max(xf[1] * 1.3, p.orNum("x3", 6000));
            for (int b = 0; b < 3; b++) xl[b] = std::isfinite(xf[b]) && xf[b] > 0 ? std::log(xf[b]) : NAN;
        }
        if (!haveK) xStep();
        const int sol = js::toInt32(p.num("solo"));
        const double gmT = dB(p.orNum("mg", 0)), gsT = dB(p.orNum("sg", 0)), goT = dB(p.orNum("out", 0));
        double wT[4] = {p.nnNum("w1", 100) / 100, p.nnNum("w2", 100) / 100, p.nnNum("w3", 100) / 100, p.nnNum("w4", 100) / 100};
        if (p.truthy("bmono")) wT[0] = 0;
        kgM.rate(sr); kgS.rate(sr); kgO.rate(sr); for (auto& g : kgW) g.rate(sr);
        for (int i = 0; i < n; i++) {
            if ((i & 15) == 0 && !xSettled()) xStep();
            const double gm = kgM.step(gmT), gs = kgS.step(gsT), go = kgO.step(goT);
            for (int b = 0; b < 4; b++) w[b] = kgW[b].step(wT[b]);
            for (int c = 0; c < 2; c++) {
                const double xx = c ? R[i] : L[i];
                s2.run(c, xx, l2, h2);
                const double lo = s2.lo, hi = s2.hi;
                s1.run(c, lo, l1, h1);
                double b1 = s1.lo, b2 = s1.hi;
                s3.run(c, hi, l3, h3);
                double b3 = s3.lo, b4 = s3.hi;
                b1 = a3[0].ap(c, b1, l3, h3); b2 = a3[1].ap(c, b2, l3, h3); b3 = a1[0].ap(c, b3, l1, h1); b4 = a1[1].ap(c, b4, l1, h1);
                double* t = c ? br : bl;
                t[0] = b1; t[1] = b2; t[2] = b3; t[3] = b4;
            }
            double oL1 = 0, oR1 = 0;
            for (int b = 0; b < 4; b++) {
                const double l = bl[b], r = br[b], m = (l + r) * .5, s = (l - r) * .5;
                if (sol && sol != b + 1) continue;
                const double m2 = m * gm, sv = s * w[b] * gs;
                oL1 += m2 + sv;
                oR1 += m2 - sv;
            }
            oL[i] = f32(oL1 * go); oR[i] = f32(oR1 * go);
        }
        // (the band and output correlation meters of the worklet are not ported yet; they do not touch the sound)
    }
    void flushTiny() override {
        s2.flush(); s1.flush(); s3.flush(); a3[0].flush(); a3[1].flush(); a1[0].flush(); a1[1].flush();
        for (int i = 0; i < 4; i++) { z(w[i]); z(bl[i]); z(br[i]); }
    }
};

// ---------- vocoder ----------
struct Voc : Processor {
    double sr;
    RenderContext* ctx;
    int nb = 0;
    double phArr[6] = {0, 0, 0, 0, 0, 0}, nzField = 0, c = 0, lp = 0, hpz = 0, q = 0;
    std::vector<float> me, ce, gs;
    std::vector<double> fc, mz, cz;
    bool cf = false;
    int ckNb = -1; double ckFsh = NAN, ckBw = NAN;  // this.ck = nb+'|'+fsh+'|'+bw
    std::vector<std::array<double, 4>> mk, ck2;
    int vp = -1;
    bool haveVfr = false;
    std::vector<double> vfr, ph2, step, cc;
    KGlide kgM, kgO;   // Mix, Out
    std::vector<float> late[2]; int lateAt = 0;   // the dry sound waits for the filters (lookAhead)
    double hiss, dip = 1;                         // the corner between voice and hiss (7 kHz at 48 kHz); the dip in which the number of bands changes
    explicit Voc(RenderContext& cx) : sr(cx.sampleRate), ctx(&cx), hiss(1 - std::pow(.4, 48000 / cx.sampleRate)) {
        std::vector<double> t; vocChord("", t);   // the table of chords, made here
        for (auto* v : {&me, &ce, &gs}) v->reserve(32); fc.reserve(32); mz.reserve(64); cz.reserve(64); mk.reserve(32); ck2.reserve(32);
        for (auto* v : {&vfr, &ph2, &step, &cc}) v->reserve(32);
        build(16); for (auto& d : late) d.assign((size_t)std::max(1, lookAhead()), 0.f);
    }
    int lookAhead() const override { return (int)std::lround(.00445 * sr); }   // the filter bank's own delay, as the page measured it
    void build(int n) {
        nb = n;
        me.assign(n, 0.f); ce.assign(n, 0.f); gs.assign(n, 0.f);
        const double lo = 90, hi = js::min(12000, sr * .45);
        fc.clear();
        for (int i = 0; i < n; i++) fc.push_back(lo * js::pow(hi / lo, (double)i / (n - 1)));
        mz.assign((size_t)n * 2, 0); cz.assign((size_t)n * 2, 0);
        q = 0;
    }
    std::array<double, 4> coef(double f, double qq) const {
        const double w = TAU * f / sr, al = js::sin(w) / (2 * qq), a0 = 1 + al;
        return {al / a0, -al / a0, -2 * js::cos(w) / a0, (1 - al) / a0};
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        const int nbw = (int)js::max(4, js::min(32, js::round(p.orNum("bands", 16))));
        if (nbw != nb && (!cf || dip <= 0)) build(nbw);
        const double dipStep = (nbw != nb ? -1 : 1) / (.003 * sr);
        // task NB 1.36 (task GEM's Vocoder note 3): a wider Band width now widens the bands (lower Q); the default 1.2 keeps its Q
        const double fsh = js::pow(2.0, p.orNum("formant", 0) / 12), bw = js::max(.1, p.orNum("bw", 1.2)), qq = js::max(.5, nb * .24 / bw),
                     ca = 1 - js::exp(-1 / (js::max(.2, p.orNum("att", 3)) / 1000 * sr)),
                     cr = 1 - js::exp(-1 / (js::max(1, p.orNum("rel", 40)) / 1000 * sr)),
                     mixT = p.nnNum("mix", 100) / 100, goT = dB(p.orNum("out", 0)), un = p.orNum("sib", 0) / 100,
                     det = p.orNum("detune", 0), nz = p.orNum("noise", 0) / 100;
        const std::string cm = p.orStr("carrier", "saw");
        const int cmi = cm == "saw" ? 0 : cm == "pulse" ? 1 : cm == "square" ? 2 : 3;
        if (!cf || ckNb != nb || !(ckFsh == fsh) || !(ckBw == bw)) {
            ckNb = nb; ckFsh = fsh; ckBw = bw;
            mk.clear(); ck2.clear();
            for (double f : fc) mk.push_back(coef(f, qq));
            for (double f : fc) ck2.push_back(coef(js::min(sr * .45, f * fsh), qq));
            cf = true;
        }
        if (vp != pv || !haveVfr) {
            vp = pv; haveVfr = true;
            const double pi = p.nnNum("pitch", 48);
            cc.clear();
            // task NB 1.36 (task GEM's Vocoder note 1): the Chord menu writes only chordName; the page's CHD table decides, as the
            // worklet's x.sp does; the raw 'chord' array only when chordName is missing or unknown
            if (!vocChord(p.orStr("chordName", ""), cc)) {
                const JValue& chv = p.at("chord");
                if (Params::truthy(chv) && chv.t == JValue::Array) for (auto& e : chv.a) cc.push_back(Params::toNumber(e));
            }
            vfr.assign(1 + cc.size(), 0);
            vfr[0] = 440 * js::pow(2.0, (pi - 69) / 12);
            for (size_t j = 0; j < cc.size(); j++) vfr[j + 1] = 440 * js::pow(2.0, (pi + cc[j] - 69) / 12);
        }
        const double oct = p.orNum("oct", 0);
        if (ph2.empty() || ph2.size() != vfr.size()) { ph2.assign(vfr.size(), 0); for (auto& v : ph2) v = ctx->random.next(); }
        const int nv = (int)vfr.size();
        step.resize(vfr.size());
        for (int v = 0; v < nv; v++) step[v] = std::min(.45, vfr[v] * js::pow(2.0, oct + (nv == 1 ? 0 : (v % 2 ? det : -det)) / 1200) / sr);   // task NB 1.36: one note = no detune
        kgM.rate(sr); kgO.rate(sr);
        for (int i = 0; i < n; i++) {
            const double m = ((double)L[i] + (double)R[i]) * .5, mix = kgM.step(mixT), go = kgO.step(goT);
            double car = 0;
            for (int v = 0; v < nv; v++) {
                const double dt = step[v]; double& ph = ph2[v]; if ((ph += dt) >= 1) ph -= 1;
                if (cmi == 0) car += 2 * ph - 1 - dsp::polyBlep(ph, dt);
                else if (cmi == 3) car += js::sin(TAU * ph);
                else { const double w = cmi == 1 ? .3 : .5, q = ph < w ? ph - w + 1 : ph - w; car += (ph < w ? 1 : -1) + dsp::polyBlep(ph, dt) - dsp::polyBlep(q, dt); }
            }
            car /= js::max(1, nv) * .7;
            const double noi = ctx->random.next() * 2 - 1;
            car = car * (1 - nz) + noi * nz;
            double o = 0, oo = 0;
            for (int b = 0; b < nb; b++) {
                const auto& a = mk[b];
                const auto& a2 = ck2[b];
                const double yb = a[0] * m + mz[b * 2];
                mz[b * 2] = mz[b * 2 + 1] - a[2] * yb;
                mz[b * 2 + 1] = a[1] * m - a[3] * yb;
                const double e = js::abs(yb);
                me[b] = f32((double)me[b] + (e > me[b] ? ca : cr) * (e - (double)me[b]));
                const double yc = a2[0] * car + cz[b * 2];
                cz[b * 2] = cz[b * 2 + 1] - a2[2] * yc;
                cz[b * 2 + 1] = a2[1] * car - a2[3] * yc;
                const double g = (double)me[b] * 3.2;
                o += yc * g * (b % 2 ? .8 : 1);
                oo += yc * g * (b % 2 ? 1 : .8);
            }
            lp += (m - lp) * hiss;
            const double hf = m - lp, he = js::abs(hf);
            hpz += (he > hpz ? ca : cr) * (he - hpz);
            const double sib = noi * hpz * un * 3;
            const double dl = late[0][lateAt], dr = late[1][lateAt]; late[0][lateAt] = L[i]; late[1][lateAt] = R[i]; if (++lateAt >= (int)late[0].size()) lateAt = 0;
            dip = js::max(0, js::min(1, dip + dipStep)); const double wet = mix * go * dip * dip * (3 - 2 * dip);
            oL[i] = f32(dl * (1 - mix) + (o / nb * 2.2 + sib) * wet);
            oR[i] = f32(dr * (1 - mix) + (oo / nb * 2.2 + sib) * wet);
        }
        c += n;
        if (c >= 1024) { c = 0; drSeq++; }   // task NB 1.36: the band report, as often as the worklet posts {b}
    }
    // task NB 1.36 (task GEM's Vocoder note 2): the modulator's band levels for the display (X.m.b), nb numbers (4 to 32)
    uint32_t drSeq = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = drSeq; for (int b = 0; b < nb && b < DR_MAX; b++) o[b] = me[b]; return std::min(nb, (int)DR_MAX); }
    static bool vocChord(const std::string& k, std::vector<double>& cc) {
        static const struct { const char* k; std::vector<double> v; } T[] = {{"single", {}}, {"oct", {12}}, {"fifth", {7}}, {"power", {7, 12}},
            {"maj", {4, 7}}, {"min", {3, 7}}, {"maj7", {4, 7, 11}}, {"min7", {3, 7, 10}}, {"sus", {5, 7}}, {"maj9", {4, 7, 11, 14}}, {"min9", {3, 7, 10, 14}}};
        for (const auto& t : T) if (k == t.k) { cc = t.v; return true; }
        return false;
    }
    std::vector<std::pair<std::string, double>> meters() const override {
        std::vector<std::pair<std::string, double>> r;
        for (int b = 0; b < nb; b++) r.push_back({"b" + std::to_string(b), me[b]});
        return r;
    }
    void flushTiny() override {
        for (double& v : phArr) z(v);
        z(nzField); z(c); z(lp); z(hpz); z(q);
        for (double& v : fc) z(v);
        for (double& v : mz) z(v);
        for (double& v : cz) z(v);
        for (double& v : ph2) z(v);
        for (double& v : vfr) z(v);
        for (auto& a : mk) for (double& v : a) z(v);
        for (auto& a : ck2) for (double& v : a) z(v);
    }
};

}  // namespace mod
}  // namespace al
