// task NB FX run 44 (3 Dec): the Convolution Reverb ('conv', ND('conv') in index.html) in the native engine, with lane L's
// SND-15 True stereo. Written on the engine's ConvolverNode port (convolver.h, the Space reverb's) from the web version's code:
//   genIR(sr, p)   the generated impulse: per side filtered noise (irRng seeds 12345 / 67890) under a decay envelope with an
//                  attack, a low pass that falls with time, a one-pole low cut, the room type's early reflections (IRT), the
//                  spring's wobble, Width as mid/side, the pre-delay as leading silence, normalised by energy
//   sndCvTs(...)   True stereo: four responses L->L (g), R->L (g/2), L->R (g/2), R->R (g), g = 1/sqrt(1.25); the
//                  convolver adds the two virtual sources (Chromium's reverb.cc case 4 -> 2) and halves its normalisation
//   node           in -> ConvolverNode (normalize on) -> wet (sin(mix pi/2) * out dB * 1.6); in -> dry (cos(mix pi/2))
// Not as the web: a knob that shapes the impulse (type, decay, pre-delay, size, damping, low cut, width, True stereo) makes
// a new impulse 120 ms after it moved, and again while it goes on moving, beside the sound (aside.h: an impulse takes up to
// 30 ms, a block lasts 3). The new reverb first hears what the old one heard, as long as its tail is, so the tail that is
// ringing goes on in the new space; then the two crossfade over 20 ms. mix and out glide over 8 ms (the web sets .value). A user impulse file ('Load IR file…')
// is not in the project, so the engine plays the generated space instead (meter 'fileIR' = 1).
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include "aside.h"
#include "convolver.h"
#include "grid_device.h"
#include "params.h"
#include "../../dsp/al_dsp_base.h"

namespace al {
namespace cvr {

struct IRType { double rt; int er; double att, dn, br; int sp; };
inline IRType irType(const std::string& t) {
    if (t == "room") return {.55, 14, .004, .7, 1, 0};
    if (t == "plate") return {1, 0, .002, 1, 1.25, 0};
    if (t == "chamber") return {.8, 11, .01, .8, .95, 0};
    if (t == "cathedral") return {1.4, 7, .04, .85, .8, 0};
    if (t == "spring") return {.9, 0, .001, .5, .9, 1};
    if (t == "ambient") return {1.2, 0, .25, 1, .85, 0};
    if (t == "tile") return {.7, 18, .002, .7, 1.4, 0};
    return {1, 9, .02, .9, .9, 0};   // hall (and anything unknown)
}

struct IrRng {   // irRng(s): xorshift32 -> [-1, 1)
    uint32_t a;
    explicit IrRng(uint32_t s) : a(s ? s : 1) {}
    double operator()() { a ^= a << 13; a ^= a >> 17; a ^= a << 5; return a / 4294967296.0 * 2 - 1; }
};

struct IRSet { std::string type; double decay, pdel, size, damp, lowcut, width; bool ts; };

// genIR(sr, p) in index.html, then sndCvTs when True stereo is on: 2 or 4 responses
inline std::vector<std::vector<float>> genIR(double sr, const IRSet& s) {
    const double TAU = 2 * dsp::kPi;
    const IRType T = irType(s.type);
    const double dec = std::min(14.0, std::max(.2, s.decay)), len = std::min(15.0, dec * 1.1 + .1);
    const size_t N = (size_t)std::floor(len * sr), pre = (size_t)std::floor(std::max(0.0, s.pdel) / 1000 * sr), tot = N + pre;
    const double size = s.size / 100, W = s.width / 100, damp = std::max(800.0, s.damp > 0 ? s.damp : 9000), lc = std::max(20.0, s.lowcut > 0 ? s.lowcut : 120);
    const double hpc = 1 - std::exp(-TAU * lc / sr), att = std::max(.0005, T.att * (.5 + size)), ks = std::pow(10, -3 / dec);
    std::vector<std::vector<float>> out(2, std::vector<float>(tot, 0.f));
    IrRng R[2] = {IrRng(12345), IrRng(67890)};
    const double kStep = std::pow(ks, 1 / sr), aStep = std::exp(-1 / (att * sr)), fStep = std::pow(.5, 1 / (sr * dec * .4 / T.br));
    for (int c = 0; c < 2; c++) {
        double lp = 0, hp = 0, kt = 1, at = 1, ft = 1;   // ks^t, exp(-t/att), .5^(t/(dec .4/br)) kept by multiplying
        IrRng& rr = R[c];
        float* o = out[c].data() + pre;
        for (size_t i = 0; i < N; i++) {
            const double t = i / sr, fc = std::max(500.0, damp * ft), a = 1 - std::exp(-TAU * fc / sr);
            lp += a * (rr() - lp);
            double y = lp * kt * (1 - at) * (T.sp ? (1 + std::sin(TAU * 28 * t + std::sin(TAU * 3 * t) * 2) * .35) : 1);
            hp += hpc * (y - hp); y -= hp;
            o[i] = (float)y;
            kt *= kStep; at *= aStep; ft *= fStep;
        }
        for (int k = 0; k < T.er; k++) {
            const double r1 = rr(), r2 = rr();
            const size_t dly = (size_t)std::floor(std::max(0.0, (.003 + (.003 + size * .03) * k * (1 + r1 * .4) + r2 * .002) * sr));
            const double g = std::pow(.82, k * .55) * (rr() > 0 ? 1 : -1);
            if (pre + dly < tot) out[c][pre + dly] += (float)(g * .9);
        }
    }
    if (W < 1) for (size_t i = 0; i < tot; i++) { const float m = (out[0][i] + out[1][i]) / 2, sd = (out[0][i] - out[1][i]) / 2; out[0][i] = (float)(m + sd * W); out[1][i] = (float)(m - sd * W); }
    double e = 0; for (size_t i = 0; i < tot; i++) e += (double)out[0][i] * out[0][i] + (double)out[1][i] * out[1][i];
    const double nrm = 1 / std::sqrt(std::max(1e-9, e)) * std::sqrt(sr / 48000) * .8;
    for (auto& ch : out) for (float& v : ch) v = (float)(v * nrm);
    if (!s.ts) return out;
    const double g = 1 / std::sqrt(1.25);   // sndCvTs: [L g, R g/2, L g/2, R g] in Chromium's order L->L, L->R ... see process4
    std::vector<std::vector<float>> q(4, std::vector<float>(tot));
    for (size_t i = 0; i < tot; i++) { q[0][i] = (float)(out[0][i] * g); q[1][i] = (float)(out[1][i] * g * .5); q[2][i] = (float)(out[0][i] * g * .5); q[3][i] = (float)(out[1][i] * g); }
    return q;
}

struct ConvReverb : shape::GridDevice {
    bool ownGain() const override { return true; }
    unsigned Q;
    double tailSleepSec() const override { return 3; }   // task NB 1.21 (perf row 34): no call once the impulse has rung out (pre-delay is under 1 s)
    // one reverb with its impulse, made and warmed up to frame `at` of what was heard
    struct Made { std::unique_ptr<cr::Reverb> cv; bool ts = false; size_t len = 0, at = 0; };
    std::unique_ptr<Made> cv, old;
    IRSet key{}, pend{};     // the impulse playing or being made; the one asked for next
    double changedAt = -1;   // the frame the impulse's knobs moved (a rebuild waits 120 ms after it)
    // what went in, newest last (whole blocks): the audio thread writes and moves `heard`, the maker reads before it
    std::vector<float> hl, hr; std::vector<uint8_t> hm; size_t hN = 0; std::atomic<size_t> heard{0};
    size_t xf = 0, xfLen = 0;
    bool built = false, fileIR = false;
    double gDry = 1, gWet = 0, tDry = 1, tWet = 0, gK = 0;
    std::vector<float> a_, b_, c_, d_, e_, f_, g_, h_;

    explicit ConvReverb(RenderContext& c) : GridDevice(c, (unsigned)std::max(1, c.quantum)), Q((unsigned)std::max(1, c.quantum)) {
        for (auto* v : {&a_, &b_, &c_, &d_, &e_, &f_, &g_, &h_}) v->assign(Q, 0.f);
        gK = std::exp(-1 / (.002 * c.sampleRate));   // 2 ms one-pole: settled (-80 dB) in about 9 ms
    }
    ~ConvReverb() override { slot.close(); }
    static double fin(double v, double d) { return std::isfinite(v) ? v : d; }
    IRSet readSet() const {
        IRSet s;
        const JValue& t = p.at("type"); s.type = t.t == JValue::String ? t.s : "hall";
        s.decay = fin(p.nnNum("decay", 2.4), 2.4); s.pdel = fin(p.nnNum("pdel", 10), 10); s.size = fin(p.nnNum("size", 50), 50);
        s.damp = fin(p.nnNum("damp", 9000), 9000); s.lowcut = fin(p.nnNum("lowcut", 120), 120); s.width = fin(p.nnNum("width", 100), 100);
        const JValue& v = p.at("ts"); s.ts = v.t == JValue::Bool ? v.b : (v.t == JValue::Number ? v.n != 0 : false);
        return s;
    }
    static bool same(const IRSet& a, const IRSet& b) {
        const auto eq = [](double x, double y, double step) { return std::lround(x * step) == std::lround(y * step); };
        return a.type == b.type && a.ts == b.ts && eq(a.decay, b.decay, 1e4) && eq(a.pdel, b.pdel, 1e3) && eq(a.size, b.size, 1e3) && eq(a.damp, b.damp, 100) && eq(a.lowcut, b.lowcut, 100) && eq(a.width, b.width, 1e3);
    }
    std::unique_ptr<Made> make(const IRSet& s) const {
        const auto ir = genIR(ctx.sampleRate, s);
        std::unique_ptr<Made> m(new Made);
        m->len = ir[0].size(); m->ts = s.ts;
        m->cv.reset(new cr::Reverb(ir, (float)ctx.sampleRate, Q, true, 0, 32768));
        return m;
    }
    // a new one that has heard what the old one heard: as far back as its tail reaches, up to now
    std::unique_ptr<Made> makeWarm(const IRSet& s) const {
        NodeFloatState fz;
        std::unique_ptr<Made> m = make(s);
        std::vector<float> x(4 * Q);
        const size_t h = heard.load(std::memory_order_acquire), back = std::min({h, (m->len / Q + 1) * Q, hN - hN / 8});
        for (m->at = h - back; m->at < heard.load(std::memory_order_acquire); m->at += Q) hear(*m, x.data(), x.data() + Q, x.data() + 2 * Q, x.data() + 3 * Q);
        return m;
    }
    void hear(Made& m, float* a, float* b, float* t1, float* t2) const {   // the block at m.at; what comes out is over already
        const size_t i = m.at & (hN - 1);
        run(m, &hl[i], &hr[i], hm[i / Q] != 0, a, b, t1, t2);
    }
    void apply(bool first) {
        const IRSet s = readSet();
                const JValue& src = p.at("src"); fileIR = src.t == JValue::String && src.s == "file";
        if (first || !cv) { cv = make(s); key = s; }
        else if (!same(s, key)) { pend = s; if (changedAt < 0) changedAt = now(); }
        else changedAt = -1;
        const double m = std::min(100.0, std::max(0.0, fin(p.nnNum("mix", 30), 30))) / 100, og = fin(p.nnNum("out", 0), 0);
        tDry = std::cos(m * dsp::kPi / 2);
        tWet = std::sin(m * dsp::kPi / 2) * std::pow(10, og / 20) * 1.6 * shape::ogGain(p);
        tDry *= shape::ogGain(p);
        if (first) { gDry = tDry; gWet = tWet; }
    }
    void ready() override { ensure(); }   // the first impulse on the loading thread
    void ensure() override {
        if (!built) { built = true; apply(true); }
        if (hN) return;
        hN = Q; const double want = std::min(15.5, std::max(2.5, fin(p.nnNum("decay", 2.4), 2.4) * 1.25)) * ctx.sampleRate; while (hN < want) hN <<= 1;
        hl.assign(hN, 0.f); hr.assign(hN, 0.f); hm.assign(hN / Q, 1);
        slot.open(ctx.taps);
    }
    void set(const JValue& np) override { const bool first = !built; Processor::set(np); built = true; apply(first); }
    bool keepsMono() const override { return false; }

    void run(Made& m, const float* iL, const float* iR, bool mono, float* oL, float* oR, float* t1, float* t2) const {
        if (m.cv->responses() == 4) m.cv->process4(iL, iR, mono, oL, oR, t1, t2, Q);
        else m.cv->process(iL, iR, mono, oL, oR, Q);
    }
    void block(float* L, float* R, double frame) override {
        if (changedAt > frame) changedAt = frame;
        if (changedAt >= 0 && frame - changedAt >= .12 * ctx.sampleRate && !old && hN && slot.ask([&](IRSet& w) { w = pend; })) { changedAt = -1; key = pend; }
        const bool mono = monoIn;
        const float* iR = mono ? L : R;
        const size_t h = heard.load(std::memory_order_relaxed);
        if (!old) if (std::unique_ptr<Made> m = slot.take()) {
            for (; m->at < h; m->at += Q) hear(*m, e_.data(), f_.data(), g_.data(), h_.data());   // the blocks since it was handed over
            old = std::move(cv); cv = std::move(m); xf = 0; xfLen = (size_t)std::max<double>(Q, std::floor(.02 * ctx.sampleRate));
        }
        if (hN) {
            const size_t i = h & (hN - 1);
            std::copy(L, L + Q, &hl[i]); std::copy(iR, iR + Q, &hr[i]); hm[i / Q] = mono;
            heard.store(h + Q, std::memory_order_release);
        }
        run(*cv, L, iR, mono, e_.data(), f_.data(), g_.data(), h_.data());
        if (old) {
            run(*old, L, iR, mono, c_.data(), d_.data(), g_.data(), h_.data());
            for (unsigned i = 0; i < Q; i++) {   // straight: the two tails are nearly the same sound
                const float a = (float)std::min(1.0, (double)(xf + i) / xfLen);
                e_[i] = c_[i] + (e_[i] - c_[i]) * a; f_[i] = d_[i] + (f_[i] - d_[i]) * a;
            }
            xf += Q; if (xf >= xfLen) slot.drop(std::move(old));
        }
        if (std::fabs(gDry - tDry) < 1e-7) gDry = tDry;
        if (std::fabs(gWet - tWet) < 1e-7) gWet = tWet;
        for (unsigned i = 0; i < Q; i++) {
            gDry = tDry + (gDry - tDry) * gK; gWet = tWet + (gWet - tWet) * gK;
            const float dl = L[i], dr = mono ? L[i] : R[i];
            L[i] = (float)(dl * gDry + e_[i] * gWet);
            R[i] = (float)(dr * gDry + f_[i] * gWet);
        }
    }
    std::vector<std::pair<std::string, double>> meters() const override {
        return {{"addedLatency", (double)addedLatency()}, {"irFrames", cv ? (double)cv->len : 0.0}, {"trueStereo", cv && cv->ts ? 1.0 : 0.0}, {"fileIR", fileIR ? 1.0 : 0.0},
                {"stages", cv ? (double)cv->cv->stages() : 0.0}};
    }
    Slot<IRSet, Made> slot{[this](const IRSet& s) { return makeWarm(s); }};
};

}  // namespace cvr
}  // namespace al
