// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Outboard ('outbd'), 30 Dec 2026: sends a track to hardware on other outputs of the sound card and takes what comes back from its
// inputs, in time with the song. An insert (a compressor, a pedal), a send alone, or an input alone (a synth that a MIDI track plays).
//
// The way through the hardware takes a while (the card's buffers, its converters). Measure finds that time with six chirps, `delay`
// holds it, lookAhead() tells delay compensation: the whole song waits for the hardware, and Mix blends with a dry sound just as late.
// The hub (mix/outboard_hub.h) carries the sound between the devices and the card.
// An export, a freeze and a second copy of the song have no hardware: there the sound goes through untouched (RenderContext::taps).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "device.h"
#include "../mix/outboard_hub.h"

namespace al {
namespace outb {

struct Outboard : Processor {
    static constexpr double MOST = .5;                   // seconds the way may take
    RenderContext& c; int to = -1, in0 = -1, in1 = -1; uint32_t id = 0;
    std::vector<float> line[2]; size_t at = 0; int late = 0, was = 0; double turn = 1;
    double gS = 0, gR = 0, mix = 1, have = 0; bool set1 = false; uint32_t tick = 0; int off = 0; int64_t pos = 0;
    float pS = 0, pR = 0, rS = 0, rR = 0; int count = 0; uint32_t seq = 0; int state = 0;
    explicit Outboard(RenderContext& cx) : c(cx) {
        size_t n = 1; while (n < (size_t)(MOST * c.sampleRate) + 2) n <<= 1;
        for (auto& l : line) l.assign(n, 0.f);
    }
    double num(const char* k, double d, double lo, double hi) const { const double v = p.num(k); return std::isfinite(v) ? std::max(lo, std::min(hi, v)) : d; }
    static double gain(double db, double off) { return db <= off ? 0 : std::pow(10, db / 20); }
    void ready() override {
        read(); late = was = lookAhead();
        if (c.taps) { hub().make(); if (const JValue& n = p.at("_nbid"); n.t == JValue::String) id = numberOf(n.s); }
    }
    void set(const JValue& np) override { Processor::set(np); read(); }
    void read() {
        auto text = [&](const char* k) { const JValue& v = p.at(k); return v.t == JValue::String ? v.s : std::string("off"); };
        const std::string o = text("out"), i = text("in");   // "p1".. a pair, "m1".. one channel, "off"
        auto after = [](const std::string& s) { int v = 0; for (size_t k = 1; k < s.size(); k++) { if (s[k] < '0' || s[k] > '9' || v > 99) return -1; v = v * 10 + (s[k] - '0'); } return v - 1; };
        to = !o.empty() && o[0] == 'p' ? std::min(after(o), Hub::PAIRS - 1) : -1;
        const int k = i.empty() || i == "off" ? -1 : after(i);
        in0 = k < 0 ? -1 : i[0] == 'p' ? 2 * k : k; in1 = k < 0 ? -1 : i[0] == 'p' ? 2 * k + 1 : k;
    }
    // a song that plays through the card, and something to wait for
    int lookAhead() const override { return c.taps && in0 >= 0 && to >= 0 ? (int)std::llround(num("delay", 0, 0, MOST * 1000) * .001 * c.sampleRate) : 0; }
    bool hardware() const override { return true; }
    bool runsOnSilence() const override { return true; }   // the hardware rings on, a synth plays by itself
    bool wholeBlocks() const override { return true; }
    void flushTiny() override {}
    int drRead(float* o, uint32_t& s) const override { s = seq; o[0] = (float)state; o[1] = rS; o[2] = rR; return seq ? 3 : 0; }

    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        Hub& H = hub(); const bool there = c.taps && H.carries();
        if (there) { if (tick != H.tick) { tick = H.tick; off = 0; } }
        const bool out = there && H.hasOut(to), back = there && in0 >= 0 && H.hasIn(in0) && H.hasIn(in1);
        const bool test = there && id && H.who.load(std::memory_order_relaxed) == id && H.trip.measures();
        if (out) H.use(to, off + n);
        // the hardware's sound takes over where there is one; a send alone leaves the track as it is
        const double wantS = gain(num("send", 0, -60, 12), -60), wantR = gain(num("ret", 0, -60, 24), -60), wantM = num("mix", 100, 0, 100) / 100, wantH = back && (out || to < 0) ? 1 : 0;
        if (!set1) { gS = wantS; gR = wantR; mix = wantM; set1 = true; }
        const double k = 1 - std::exp(-1 / (.01 * c.sampleRate)); const size_t M = line[0].size() - 1;
        if (const int l = std::min(lookAhead(), (int)M); l != late && turn >= 1) { was = late; late = l; turn = 0; }
        const double step = 1 / (.01 * c.sampleRate); const int64_t ns = (int64_t)((double)pos * 1e9 / c.sampleRate);
        float tL[256], tR[256]; int a = 0;
        while (a < n) {                                   // the test's blocks are short ones of its own
            const int m = std::min(n - a, 256);
            for (int i = 0; i < m; i++) { gS += (wantS - gS) * k; tL[i] = (float)(L[a + i] * gS); tR[i] = (float)(R[a + i] * gS); }
            const int64_t t = ns + (int64_t)((double)a * 1e9 / c.sampleRate);
            if (test) H.trip.out(tL, tR, m, t);
            if (out) for (int i = 0; i < m; i++) { H.send(to, off + a + i, tL[i], tR[i]); pS = std::max(pS, std::max(std::fabs(tL[i]), std::fabs(tR[i]))); }
            for (int i = 0; i < m; i++) { tL[i] = back ? H.back(in0, off + a + i) : 0.f; tR[i] = back ? H.back(in1, off + a + i) : 0.f; }
            if (test) { const float* x[2] = {tL, tR}; H.trip.in(x, 2, m, t); }
            for (int i = 0; i < m; i++) {
                line[0][at] = L[a + i]; line[1][at] = R[a + i];
                double dl = line[0][(at - (size_t)late) & M], dr = line[1][(at - (size_t)late) & M];
                if (turn < 1) { dl += (line[0][(at - (size_t)was) & M] - dl) * (1 - turn); dr += (line[1][(at - (size_t)was) & M] - dr) * (1 - turn); turn += step; }
                at = (at + 1) & M;
                gR += (wantR - gR) * k; mix += (wantM - mix) * k; have += (wantH - have) * k; if (std::fabs(wantH - have) < 1e-5) have = wantH;
                const double wl = test ? 0 : tL[i] * gR, wr = test ? 0 : tR[i] * gR, g = mix * have;
                pR = std::max(pR, (float)std::max(std::fabs(wl), std::fabs(wr)));
                oL[a + i] = (float)(dl * (1 - g) + wl * g); oR[a + i] = (float)(dr * (1 - g) + wr * g);
            }
            a += m;
        }
        off += n; pos += n;
        if ((count += n) >= (int)(c.sampleRate / 30)) {   // 30 times a second: what the picture shows
            count = 0; rS = pS; rR = pR; pS = pR = 0; seq++;
            state = (out ? 1 : 0) | (back ? 2 : 0) | (test ? 4 : 0) | 8;
        }
    }
};

}  // namespace outb
}  // namespace al
