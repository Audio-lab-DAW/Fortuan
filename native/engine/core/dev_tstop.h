// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Tape Stop ('tstop'), written fresh 27 Dec 2026: a pattern of 16 steps on the song's beats (or Trigger, `hold`) in which the sound
// is played from a memory of the last seconds instead.
//
//   fx     tape      slows down to a stand in `stop` ms
//          half      half speed
//          double    the last step once more at double speed, and again when it has caught up
//          rev       backwards, with a speed that changes on the way (`curve`, tape_read.h), only from a step with a peak over `hit` dB
//          stutter   the last `slen` over and over
//   rate   how long a step is; `steps` which of them play
//
// One head reads the memory, `ago` frames behind the newest one. Whatever makes it jump (a step begins or ends, a stutter comes
// round, the memory runs out) is a splice of 1.5 ms between the old place, which plays on, and the new one. All reads go through
// the 32-tap sinc, so slow is not dull and fast does not fold back.
#pragma once
#include <cmath>
#include <string>
#include "device.h"
#include "dev_modulation.h"   // cho_sdiv: note lengths in beats
#include "tape_read.h"

namespace al {
namespace mod {

struct TapeStop : Processor {
    enum Kind { Tape, Half, Double, Reverse, Stutter, Dry };
    struct Head { Kind kind = Dry; double ago = 0, frames = 0, speed = 1; };   // frames: since it began
    double sr; RenderContext& c;
    tape::Ring mem; tape::Peaks loud;
    Head now, was; double splice = 1;   // the share of `now`
    double slice = 0, asked = NAN; bool on = false;
    explicit TapeStop(RenderContext& cx) : sr(cx.sampleRate), c(cx) { mem.make(sr * 8); loud.make(sr * 8); }
    bool runsOnSilence() const override { return true; }
    // while nothing asks for it, once its tape holds only silence; then nothing of it depends on how long it slept
    double tailSleepSec() const override {
        if (on || splice < 1 || p.truthy("hold")) return 0;
        const JValue& s = p.at("steps");
        if (s.t == JValue::Array) for (const JValue& v : s.a) if (Params::truthy(v)) return 0;
        return 8.5;
    }
    void jump(Kind k, double ago) { was = now; now = Head(); now.kind = k; now.ago = ago; splice = 0; }
    // where a head of this kind begins
    double start(Kind k, double step) const { return k == Double ? std::min(step, mem.most() - 64) : k == Stutter ? slice : 0; }
    struct Set { double stop, step; int curve; };
    void play(Head& h, const Set& s, double dl, double dr, double& l, double& r) const {
        if (h.kind == Dry) { l = dl; r = dr; return; }
        double level = 1;
        switch (h.kind) {
            case Tape: { const double v = std::max(0.0, 1 - (h.frames + 1) / s.stop); h.speed = v * v; level = std::min(1.0, h.speed * 50); break; }
            case Half: h.speed = .5; break;
            case Double: h.speed = 2; break;
            case Reverse: h.speed = -tape::pace(s.curve, std::fmod(h.frames, s.step) / s.step); break;
            default: h.speed = 1;
        }
        h.ago = tape::clamp(h.ago + 1 - h.speed, 0, mem.most()); h.frames++;
        if (level <= 0) { l = r = 0; return; }
        const double d = h.kind == Stutter ? h.ago : std::max(17.0, h.ago), whole = std::ceil(d);   // the sinc looks 16 frames ahead
        mem.readAt(mem.w - (unsigned)whole, whole - d, h.speed, l, r); l *= level; r *= level;
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        // The app sends note lengths ('1/4', '1/16'), played on the song's beat line. Numbers with a tempo and a start (`run`, `bpm`,
        // `t0`) are from songs of the first versions.
        const bool notes = p.at("rate").t == JValue::String || p.at("slen").t == JValue::String;
        const double bpm = notes ? (c.bpm > 1 ? (double)c.bpm : 120.0) : p.orNum("bpm", 120), beatLen = 60 / bpm * sr;
        auto len = [](const std::string& s) { const double b = cho_sdiv(s); return b > 0 ? b : .25; };
        const double step = notes ? len(p.orStr("rate", "1/4")) : p.orNum("rate", .25), stut = notes ? len(p.orStr("slen", "1/16")) : p.orNum("len", 1.0 / 8);
        const std::string fx = p.orStr("fx", "tape");
        const Kind kind = fx == "half" ? Half : fx == "double" ? Double : fx == "rev" ? Reverse : fx == "stutter" ? Stutter : Tape;
        const bool hold = p.truthy("hold"), run = notes || p.truthy("run");
        const JValue& steps = p.at("steps"); const size_t many = steps.t == JValue::Array ? steps.a.size() : 0;
        const float least = kind == Reverse ? tape::hitLevel(p.nnNum("hit", -60)) : 0;
        const Set set{std::max(20.0, p.orNum("stop", 400)) * sr / 1000, std::max(64.0, step * beatLen), kind == Reverse ? tape::curveOf(p.orStr("curve", "even")) : 0};
        const double beat0 = notes ? (double)c.beat0 + (winStart + winOff) / beatLen : (winStart + winOff - p.num("t0") * sr) / beatLen;
        const double join = 1 / (.0015 * sr), most = mem.most() - 64;
        for (int i = 0; i < n; i++) {
            const double beat = run ? beat0 + i / beatLen : -1, at = beat >= 0 ? std::floor(beat / step + 1e-6) : 0;
            bool want = hold || (beat >= 0 && many && Params::truthy(steps.a[(size_t)std::fmod(at, (double)many)]));
            if (!want) asked = NAN;
            else if (!on && least > 0) {   // asked once in every step, until a loud one turns the tape round
                if (at == asked) want = false; else { asked = at; want = loud.last(set.step) >= least; }
            }
            loud.push(L[i], R[i]); mem.push(L[i], R[i]);
            if (want && (!on || now.kind != kind)) { slice = std::min(most, std::max(64.0, std::round(stut * beatLen))); jump(kind, start(kind, set.step)); }
            else if (!want && on) jump(Dry, 0);
            else if (want && splice >= 1) {
                if (kind == Stutter) { if (now.frames >= slice) jump(kind, now.ago + slice > most ? slice : now.ago + slice); }
                else if (now.ago >= most || (kind == Double && now.ago <= 80)) jump(kind, start(kind, set.step));
            }
            on = want;
            double l, r; play(now, set, L[i], R[i], l, r);
            if (splice < 1) {
                double a, b; play(was, set, L[i], R[i], a, b);
                splice = std::min(1.0, splice + join); const double k = splice * splice * (3 - 2 * splice);
                l = a + (l - a) * k; r = b + (r - b) * k;
            }
            oL[i] = (float)l; oR[i] = (float)r;
        }
        if ((shown += n) >= 1024) { shown = 0; drSeq++; }   // the platter's report, about 47 times a second
    }
    int shown = 0; uint32_t drSeq = 0;
    std::vector<std::pair<std::string, double>> meters() const override { return {{"eng", on ? 1.0 : 0.0}, {"sp", now.speed}}; }
    int drRead(float* o, uint32_t& seq) const override { seq = drSeq; o[0] = on ? 1.f : 0.f; o[1] = (float)(on ? now.speed : 1.0); return 2; }
    void flushTiny() override {}
};

}  // namespace mod
}  // namespace al
