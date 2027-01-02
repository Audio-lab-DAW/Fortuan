// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Timeless delay ('tdelay'): a tape-like delay whose repeats wobble, darken and saturate.
//
// Written again on 27 Dec 2026, sample by sample. The first version copied the web app's node graph with its faults: each
// repeat came one block (128 frames) later than the one before, the delay time slid up from 0 at the start of a song, and
// Ping-pong left the right side silent (each side fed itself). Tone, levels and the wobble are as they were.
//   in -> line -> high pass -> low pass -> Diffusion -> Drive and Tape -> wet, and times Feedback back into the line
//   stereo: Width sets the right side up to 6 % later than the left, with the wobble turned the other way
//   Ping-pong: both inputs go into the left line, each line feeds the other: left, right, left, both as late as the time says
// The Drive's and the Tape's curves run at 2x (Hi-Fi 4x) and the line is read earlier by what that costs. At 1x on light devices and
// while High cut stays under 7 kHz: the overtones of so dark a sound do not reach the edge of the band.
#pragma once
#include "../../dsp/al_dsp.h"
#include "../../dsp/al_fracdelay.h"
#include "../../dsp/al_halfband.h"
#include "device.h"
#include "chord_echo.h"
#include "dev_nb.h"
#include "echo_groove.h"
#include "filter_models.h"

namespace al {
namespace tdl {

struct TDelay : Processor {
    ChordEcho chordEcho;
    bool followsHarmony() const override { return chordEcho.enabledAt(*this); }
    struct Bend { dsp::Os24 os; dsp::AdState aD, aT; dsp::AdaaFlat fD, fT; };   // one rate's filters and curves
    struct Side {
        std::vector<float> line; dsp::Biquad hp, lp; nb::EchoAp ap; Bend b, was;   // was: the rate before, while it fades out
        double dull = 0, x1 = 0, y1 = 0;   // the tape's low pass and its DC block
    };
    RenderContext& c; const double sr; Side S[2], E[2]; EchoGroove gv;   // E: the second pair of lines, for Swing (echo_groove.h)
    int w = 0, mask = 0, os = 1, osWas = 1, turn = 0, turnN = 1; double early = 0, earlyK = 0;   // early: what the 2x and 4x filters hold back, in frames
    dsp::Smoother tm, fb, wet, wow, wid, lc, hc, drv, tape, tapeOn, pp; double ph = -1, dif = 0, env = 0, dg = 1; bool first = true;
    double tk = 1, bias = 0, kt = 1, tb = 0, nt = 1, ca = 1;   // the curves' numbers for the Drive and the Tape heard now
    const dsp::FracKernel& frac = dsp::FracKernel::get(); const dsp::AdCurve& bend = vfilt::Curves::get().bend;

    explicit TDelay(RenderContext& cx) : c(cx), sr(cx.sampleRate) {
        size_t n = 1; while (n < (size_t)(sr * 4.4)) n *= 2;
        mask = (int)n - 1; for (Side* q : {S, E}) for (int k = 0; k < 2; k++) q[k].line.assign(n, 0.f);
        gv.init(sr, n);
        static const double ML[4] = {4.1, 6.3, 9.7, 13.9}, MR[4] = {4.7, 7.1, 10.9, 15.1};
        S[0].ap.init(ML, sr); S[1].ap.init(MR, sr); E[0].ap.init(ML, sr); E[1].ap.init(MR, sr);
        tm.setTime(50, sr); for (dsp::Smoother* s : {&fb, &wet, &wow, &wid, &pp}) s->setTime(10, sr);
        for (dsp::Smoother* s : {&lc, &hc}) s->setTime(15, sr / kStep);
        drv.setTime(15, sr / kStep); tape.setTime(5, sr / kStep); tapeOn.setTime(5, sr);
    }
    bool runsOnSilence() const override { return true; }   // the repeats go on after the input stops
    double tailSleepSec() const override { return first || wet.v < .01 ? 0 : 3 + tm.v * 1.06 + (gv.on ? 1.3 : 0); }   // at Mix 0 nobody hears whether they are over

    static constexpr int kStep = 16;   // the filters and the curves follow their dials every 16 frames
    int step = 0;
    void targets() {
        auto pc = [&](const char* k, double d) { return dsp::clampd(p.nnNum(k, d), 0, 100) / 100; };
        const double beats = nb::syncBeats(p.at("sync").t == JValue::String ? p.at("sync").s : std::string());
        tm.set(dsp::clampd(beats > 0 ? beats * 60 / std::max(20.0, double(c.bpm)) : p.nnNum("time", .375), .001, 4));
        fb.set(pc("feedback", 45)); wet.set(pc("mix", 28)); wow.set(pc("wow", 30) * .004); wid.set(pc("width", 60)); pp.set(p.truthy("ping") ? 1 : 0);
        lc.set(std::log(dsp::clampd(p.nnNum("lowcut", 180), 10, .45 * sr))); hc.set(std::log(dsp::clampd(p.nnNum("highcut", 4500), 20, .45 * sr)));
        drv.set(1 + pc("drive", 35) * 6); tape.set(pc("tape", 0)); tapeOn.set(tape.target > 0 ? 1 : 0);
        const std::string q = p.at("_sq").t == JValue::String ? p.at("_sq").s : std::string();
        const bool bright = p.nnNum("highcut", 4500) > 7000;
        const int o = q == "clean" ? 4 : q == "classic" || q == "eco" ? 1 : bright || (os > 1 && !first) ? 2 : 1;
        if (o != os && turn == 0) {   // the new rate fades in over 20 ms while the read place moves by what it holds back
            osWas = os; os = o; turnN = first ? 0 : (int)(.02 * sr); turn = turnN;
            for (Side* q : {S, E}) for (int k = 0; k < 2; k++) { q[k].was = q[k].b; q[k].b = {}; }
            const double to = os == 4 ? 5.6 : os == 2 ? 4.6 : 0; if (first) early = to; else earlyK = (to - early) / turnN;
        }
        if (first) {
            for (dsp::Smoother* s : {&tm, &fb, &wet, &wow, &wid, &pp, &lc, &hc, &drv, &tape, &tapeOn}) s->snap(s->target);
            dif = pc("diff", 0); ph = c.currentTime() * p.nnNum("rate", .6); shape(true); first = false;
        }
    }
    void shape(bool all) {
        if (all || lc.moving() || hc.moving()) {
            static const double Q = std::pow(10.0, 1 / 20.0);   // 1 dB up at the edge
            const auto h = dsp::Biquad::highpass(std::exp(lc.tick()), Q, sr), l = dsp::Biquad::lowpass(std::exp(hc.tick()), Q, sr);
            for (Side* q : {S, E}) for (int k = 0; k < 2; k++) { q[k].hp.shape(h); q[k].lp.shape(l); }
        }
        if (all || drv.moving()) tk = std::tanh(drv.tick());
        if (all || tape.moving()) {
            const double t = tape.tick(); bias = .35 * t; kt = 1 + 1.2 * t; tb = std::tanh(bias); nt = 1 / (kt * (1 - tb * tb));
            ca = 1 - std::exp(-dsp::kTau * std::min(16000 * (1 - .6 * t), .45 * sr) / sr);
        }
    }
    double soft(double u) const {   // tanh from the shared table, a straight line between its 256 points per unit
        const double q = (dsp::clampd(u, -8, 7.999) + 8) * dsp::AdCurve::kPer; const int i = (int)q; const double* e = &bend.t[2 * (size_t)i + 1];
        return (e[0] + (e[2] - e[0]) * (q - i)) * dsp::AdCurve::kPer;
    }
    double curve(Bend& s, int os, double x, double on) {
        const double k = drv.v; double b[4]; s.os.up(os, x, b);
        for (int j = 0; j < os; j++) {
            double v = b[j];
            v = os > 1 ? s.fD.tick(bend.tick(s.aD, k * v)) / tk : soft(k * v) / tk;
            if (on > 0) { const double u = kt * v + bias, o = os > 1 ? s.fT.tick(bend.tick(s.aT, u)) : soft(u); v += ((o - tb) * nt - v) * on; }
            b[j] = v;
        }
        return s.os.down(os, b);
    }
    // Drive: tanh(k x) / tanh(k). Tape: a lopsided tanh, a low pass and a DC block, faded in by `on`
    double curves(Side& s, double x, double on, double rDc) {
        double v = curve(s.b, os, x, on);
        if (turn > 0) v += (curve(s.was, osWas, x, on) - v) * turn / turnN;
        if (on > 0) {
            s.dull += ca * (v - s.dull); const double y = s.dull - s.x1 + rDc * s.y1; s.x1 = s.dull; s.y1 = y;
            v += (y - v) * on;
        }
        return v;
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        targets();
        const bool colour = chordEcho.prepare(*this, sr, n);
        const double inc = dsp::clampd(p.nnNum("rate", .6), 0, 40) / sr, dT = dsp::clampd(p.nnNum("diff", 0), 0, 100) / 100, duck = dsp::clampd(p.nnNum("duck", 0), 0, 100) / 100;
        const double rDc = std::exp(-dsp::kTau * 20 / sr), cA = std::exp(-1 / (.003 * sr)), cR = std::exp(-1 / (.25 * sr)), cG = std::exp(-1 / (.002 * sr));
        if (duck == 0 && dg > .99999) { env = 0; dg = 1; }
        auto pm = [&](const char* k) { return dsp::clampd(p.nnNum(k, 0), -100, 100) / 100; };
        gv.set(pm("swing"), pm("lean"), tm.target * sr, 60.0 / std::max(20.0, double(c.bpm)) * sr, pp.target > .5);
        for (int i = 0; i < n; i++) {
            if (step-- <= 0) { step = kStep - 1; shape(false); }
            const double t = tm.tick(), g = fb.tick(), side = wid.tick(), x = pp.tick(), lfo = std::sin(dsp::kTau * ph) * wow.tick();
            ph += inc; if (ph >= 1) ph -= std::floor(ph);
            if (dif != dT) { dif += (dT - dif) * .002; if (dT == 0 && dif < 1e-6) { dif = 0; for (Side* q : {S, E}) for (int k = 0; k < 2; k++) q[k].ap.clear(); } }
            const double tR = t * (1 + (1 - x) * side * .06), on = tapeOn.tick(), at[2] = {t + lfo, tR - lfo * side}; double y[2], z2[2] = {0, 0}, h[2];
            const bool gr = gv.on; if (gr) gv.tick(t * sr);
            const double A = gr ? gv.ahead : 0;
            auto pass = [&](Side& s, int k) {
                double v = s.lp.run(s.hp.run(dsp::fracRead(frac, s.line.data(), mask, w, dsp::clampd(at[k], 0, 4.3) * sr - 1 - early - A)));
                if (dif > 0) v = v * (1 - dif) + s.ap.tick(v) * dif;
                return curves(s, v, on, rDc);
            };
            for (int k = 0; k < 2; k++) { h[k] = y[k] = pass(S[k], k); gv.after[k].push(y[k]); }
            double q = 0;
            if (gr) {   // Swing and Lean: the loop hears the echoes on time, we hear them moved
                for (int k = 0; k < 2; k++) gv.after[2 + k].push(pass(E[k], k));
                h[0] = gv.heard(0, gv.odd.v) + gv.heard(2, gv.even.v); h[1] = gv.heard(1, gv.odd.v + x * (gv.even.v - gv.odd.v)) + gv.heard(3, gv.even.v);
                q = gv.second.v * (1 - x); for (int k = 0; k < 2; k++) { y[k] = gv.back(k); z2[k] = gv.back(2 + k); }
            }
            if (turn > 0) { early += earlyK; if (--turn == 0) early = os == 4 ? 5.6 : os == 2 ? 4.6 : 0; }
            const double l = L[i], r = R[i];
            w = (w + 1) & mask;
            if (gr) {
                for (int k = 0; k < 2; k++) E[k].line[(size_t)w] = (float)(g * q * y[k]);
                S[0].line[(size_t)w] = (float)(l + x * .5 * (r - l) + g * ((1 - x) * (1 - q) * y[0] + x * y[1] + z2[0]));
                S[1].line[(size_t)w] = (float)((1 - x) * r + g * ((1 - x) * (1 - q) * y[1] + x * y[0] + z2[1]));
            } else {
                S[0].line[(size_t)w] = (float)(l + x * .5 * (r - l) + g * (y[0] + x * (y[1] - y[0])));
                S[1].line[(size_t)w] = (float)((1 - x) * r + g * (y[1] + x * (y[0] - y[1])));
            }
            double m = wet.tick();
            if (duck > 0 || dg < .99999) {   // Duck: the dry sound's peak (3 ms, 250 ms) turns the repeats down
                const double a = std::max(std::fabs(l), std::fabs(r));
                env = a > env ? env * cA + a * (1 - cA) : env * cR + a * (1 - cR);
                const double to = 1 - duck * std::min(1.0, env * 3); dg = to + (dg - to) * cG; m *= dg;
            }
            if (colour) chordEcho.colourAt(*this, sr, i, h[0], h[1]);
            oL[i] = (float)(l + m * h[0]); oR[i] = (float)(r + m * h[1]);
        }
    }
    void flushTiny() override {
        z(env);
        for (Side* q : {S, E}) for (int k = 0; k < 2; k++) { Side& s = q[k]; s.hp.flushState(); s.lp.flushState(); s.b.os.flushAll(); s.b.fD.flushAll(); s.b.fT.flushAll(); z(s.dull); z(s.x1); z(s.y1); }
    }
    std::vector<std::pair<std::string, double>> meters() const override { return {{"delayFrames", tm.v * sr}}; }
};

}  // namespace tdl
}  // namespace al
