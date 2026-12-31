// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Tape & Vinyl ('wear', Ilja's pick "Tape, cassette and vinyl insert", 31 Dec 2026): wobble, hiss, head bump and wear, and no echo.
//
//   Wobble     the sound is read from a short memory whose length sways: a slow wow (tape reels, the vinyl's turn at 33 1/3) and a
//              quick flutter. The reading head stands 5 ms back, told as look-ahead, so the track stays in time with the others.
//   Hiss       tape and cassette: noise above the lows; vinyl: a soft surface noise and crackle. It stops 2 s after the sound does,
//              so a silent track costs nothing and an export ends in silence.
//   Head bump  the lift in the lows a tape head gives (vinyl: the warmth of a pickup).
//   Wear       the top goes, the loud parts round off, tape loses its grip now and then (dropouts), a record clicks.
//   Noise, clicks, dropouts and wobble are taken from the song's own clock, so two renders are the same.
#pragma once
#include <cmath>
#include <cstdint>
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_smooth.h"
#include "device.h"
#include "tape_read.h"

namespace al {
namespace wear {

inline double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
// a number 0..1 that belongs to a place in time
inline double at01(uint64_t n, uint32_t salt) {
    uint64_t x = (n + 1) * 0x9E3779B97F4A7C15ull + salt * 0xBF58476D1CE4E5B9ull;
    x ^= x >> 31; x *= 0x94D049BB133111EBull; x ^= x >> 29;
    return (double)(x >> 11) * (1.0 / 9007199254740992.0);
}

struct Medium { double wow, wowMs, flut, flutMs, bumpHz, topHz, lowHz; };
inline constexpr Medium kMedia[3] = {
    {0.55, 1.6, 9.0, 0.055, 90, 7000, 20},     // tape
    {0.9, 2.0, 12.5, 0.075, 120, 4200, 45},    // cassette
    {0.5556, 2.4, 6.0, 0.02, 60, 6000, 30},    // vinyl: one turn in 1.8 s
};

struct Wear : Processor {
    const double sr; tape::Ring mem; const int D;
    dsp::Smoother wob, hiss, bump, age, mix, out;
    dsp::Biquad head[2], top[2], low[2], nhp[2], nlp[2];
    int medium = 0, tick_ = 0; bool first = true, dirty = true; long quiet = 0; double fade = 0, drop = 1, click = 0, clickSide = 0;
    int64_t pos = 0;
    explicit Wear(RenderContext& cx) : sr(cx.sampleRate), D(std::max(64, (int)std::lround(.005 * cx.sampleRate))) {
        mem.make(.05 * sr); dsp::FracKernel::get();
        for (dsp::Smoother* s : {&wob, &hiss, &bump, &age, &mix, &out}) s->setTime(20, sr);
        quiet = (long)(3 * sr);
    }
    bool worklet() const override { return false; }
    int lookAhead() const override { return D; }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }

    void targets() {
        auto num = [&](const char* k, double d, double a, double b) { const double v = p.nnNum(k, d); return std::isfinite(v) ? cl(v, a, b) : d; };
        const std::string m = p.orStr("medium", "tape");
        const int was = medium; medium = m == "cass" ? 1 : m == "vinyl" ? 2 : 0;
        wob.set(num("wobble", 30, 0, 100) / 100); hiss.set(num("hiss", 20, 0, 100) / 100); bump.set(num("bump", 35, 0, 100) / 100);
        age.set(num("wear", 30, 0, 100) / 100); mix.set(num("mix", 100, 0, 100) / 100); out.set(std::pow(10.0, num("out", 0, -24, 12) / 20));
        if (first) for (dsp::Smoother* s : {&wob, &hiss, &bump, &age, &mix, &out}) s->snap(s->target);
        if (first || was != medium) {
            const Medium& M = kMedia[medium];
            for (int c = 0; c < 2; c++) {
                low[c].shape(dsp::Biquad::highpass(M.lowHz, .707, sr));
                nhp[c].shape(dsp::Biquad::highpass(medium == 2 ? 300 : 1800, .707, sr));
                nlp[c].shape(dsp::Biquad::lowpass(std::min(sr * .45, medium == 2 ? 6000.0 : 12000.0), .707, sr));
            }
        }
        first = false; tick_ = 0;
    }
    void corners() {
        const Medium& M = kMedia[medium];
        const double a = age.v, f = std::min(sr * .45, 20000 * std::pow(M.topHz / 20000, a));
        const auto h = dsp::Biquad::bell(M.bumpHz, .9, 7 * bump.v, sr), t = dsp::Biquad::lowpass(f, .707, sr);
        for (int c = 0; c < 2; c++) { head[c].shape(h); top[c].shape(t); }
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        NodeFloatState fz;
        if (dirty) { targets(); dirty = false; }
        if (!R) R = L;
        monoOut = false;
        const Medium& M = kMedia[medium];
        pos = (int64_t)winStart + winOff;
        for (int i = 0; i < n; i++, pos++) {
            const double l = L[i], r = R[i];
            mem.push((float)l, (float)r);
            const double w = wob.tick(), hs = hiss.tick(), a = age.tick(), mx = mix.tick(), g = out.tick();
            const bool moved = bump.moving(); bump.tick();
            if (tick_-- <= 0) { tick_ = 31; corners(); } else if (moved && !bump.moving()) corners();
            const double t = (double)pos / sr;
            // wobble: two sine waves of the reel and one of the capstan; the head never comes nearer than 16 frames
            const double wow = std::sin(2 * M_PI * M.wow * t) * .75 + std::sin(2 * M_PI * M.wow * .37 * t + 1.7) * .25;
            const double sway = w * w * (M.wowMs * wow + M.flutMs * std::sin(2 * M_PI * M.flut * t)) * .001 * sr + w * (M.flutMs * .5 * std::sin(2 * M_PI * M.flut * 1.31 * t)) * .001 * sr;
            const double d = cl(D + sway, 16, 2 * D - 2);
            double x, y, dl, dr;
            mem.read(d, x, y); mem.read((double)D, dl, dr);
            x = low[0].run(x); y = low[1].run(y);
            x = head[0].run(x); y = head[1].run(y);
            const double k = 1 + 2.5 * a;                      // loud parts round off; quiet ones pass as they are
            if (a > 0) { x += a * (std::tanh(k * x) / k - x); y += a * (std::tanh(k * y) / k - y); }
            x = top[0].run(x); y = top[1].run(y);
            // dropouts (tape): now and then the level sags for a moment
            if (medium != 2) {
                const uint64_t slot = (uint64_t)(t * 9);
                const double want = at01(slot, 7) < .12 * a * a ? 1 - .55 * a * at01(slot, 8) : 1;
                drop += (want - drop) * (1 - std::exp(-1 / (.012 * sr)));
            } else drop = 1;
            x *= drop; y *= drop;
            // noise and clicks, only while there has been sound in the last 2 s
            if (std::fabs(l) > 1e-5 || std::fabs(r) > 1e-5) quiet = 0; else if (quiet < (long)(3 * sr)) quiet++;
            fade += ((quiet < (long)(2 * sr) ? 1.0 : 0.0) - fade) * (1 - std::exp(-1 / (.08 * sr)));
            double nl = 0, nr = 0;
            if (fade > 1e-4 && (hs > 0 || (medium == 2 && a > 0))) {
                const double amp = hs * hs * (medium == 2 ? .012 : medium == 1 ? .03 : .018);
                nl = nlp[0].run(nhp[0].run((at01((uint64_t)pos, 1) * 2 - 1) * amp));
                nr = nlp[1].run(nhp[1].run((at01((uint64_t)pos, 2) * 2 - 1) * amp));
                if (medium == 2) {
                    if (at01((uint64_t)pos, 3) < (hs * 9 + a * a * 14) / sr) { click = (.03 + .22 * at01((uint64_t)pos, 4) * at01((uint64_t)pos, 5)) * (at01((uint64_t)pos, 6) < .5 ? -1 : 1) * cl(hs + a * a, 0, 1); clickSide = at01((uint64_t)pos, 9); }
                    nl += click * (1 - .6 * clickSide); nr += click * (.4 + .6 * clickSide);
                    click *= -.55;
                    if (std::fabs(click) < 1e-6) click = 0;
                }
                nl *= fade; nr *= fade;
            } else click = 0;
            const double wl = (x + nl) * g, wr = (y + nr) * g;
            oL[i] = (float)(dl + mx * (wl - dl)); oR[i] = (float)(dr + mx * (wr - dr));
            p0 = std::max(p0, (float)std::max(std::fabs(l), std::fabs(r)));
            p1 = std::max(p1, (float)std::max(std::fabs(wl), std::fabs(wr)));
            last_ = (float)(sway / sr * 1000); lost_ = (float)(1 - drop);
        }
        if ((cnt += n) >= 512) { rr[0] = p0; rr[1] = p1; rr[2] = last_; rr[3] = lost_; p0 = p1 = 0; cnt = 0; seq_++; }
    }
    // the noise goes on for 2 s after the sound, then the device may sleep
    bool runsOnSilence() const override { return true; }
    double tailSleepSec() const override { return 2.6; }
    void flushTiny() override {
        for (int c = 0; c < 2; c++) for (dsp::Biquad* b : {&head[c], &top[c], &low[c], &nhp[c], &nlp[c]}) b->flushState();
        if (std::fabs(drop - 1) < 1e-9) drop = 1; if (fade < 1e-9) fade = 0;
    }
    // for the picture: what goes in, what comes out, how far the head has swayed (ms), how much a dropout takes
    float rr[4] = {0, 0, 0, 0}, p0 = 0, p1 = 0, last_ = 0, lost_ = 0; int cnt = 0; uint32_t seq_ = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; for (int i = 0; i < 4; i++) o[i] = rr[i]; return 4; }
};

}  // namespace wear
}  // namespace al
