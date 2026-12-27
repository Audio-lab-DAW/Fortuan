// The Limiter (27 Dec 2026): one device with three modes (`mode`).
//   master  the new sound, four stages (limiter_core.h)
//   clip    the Clipper (dev_md.h), unchanged
//   simple  the Limiter as it always was (dev_dynamics.h), unchanged. A song without `mode` is one from before and plays this
// Its numbers: gain (the push) and ceil in every mode. Master: sty 0 Clean, 1 Punch, 2 Loud and between, rls -100 faster to 100 slower,
// lnk and lnb how much left and right move together (hits, body, %), ease (dB, a part of the song turned down before it is pushed),
// tp true peak, sub a low cut at 25 Hz, live the quick version for playing.
#pragma once
#include <memory>
#include "dev_dynamics.h"
#include "dev_md.h"
#include "limiter_core.h"

namespace al {

struct MasterLimiter {
    double sr; mlim::Core full, quick; const mlim::Core full0, quick0; bool was = false, any = false;
    KGlide gain, ceil; double h[2][2] = {}; std::vector<float> a, b, c;
    float in = 0, out = 0, lastIn = 0, lastOut = 0; int cnt = 0; uint32_t seq = 0; mlim::Work last;
    static constexpr int kBlock = 256;
    explicit MasterLimiter(double rate) : sr(rate), full(rate, false), quick(rate, true), full0(full), quick0(quick), a(kBlock), b(kBlock), c(kBlock) { gain.rate(sr); ceil.rate(sr); }
    int late(const Params& p) const { return p.truthy("live") ? quick.delay : full.delay; }
    void clear() { full = full0; quick = quick0; h[0][0] = h[0][1] = h[1][0] = h[1][1] = 0; }
    void process(const Params& p, const float* L, const float* R, float* oL, float* oR, int n) {
        const bool live = p.truthy("live"), sub = p.truthy("sub");
        if (any && live != was) clear();
        any = true; was = live; mlim::Core& core = live ? quick : full;
        mlim::Set s; s.style(num(p, "sty", 1, 0, 2), num(p, "rls", 0, -100, 100) / 100); s.linkHits = num(p, "lnk", 50, 0, 100) / 100; s.linkBody = num(p, "lnb", 100, 0, 100) / 100; s.tp = p.notFalse("tp");
        const double g = mlim::lin(num(p, "gain", 0, -24, 24) + num(p, "ease", 0, -24, 0)), ce = mlim::lin(num(p, "ceil", -1, -24, 0));
        const double w = std::tan(3.14159265358979 * 25 / sr), k = 1.4142135623731, d = 1 / (1 + w * (w + k));   // the low cut
        for (int at = 0; at < n; at += kBlock) {
            const int m = std::min(kBlock, n - at);
            for (int i = 0; i < m; i++) {
                double x[2] = {L[at + i], R[at + i]};
                if (sub) for (int q = 0; q < 2; q++) { const double v3 = x[q] - h[q][1], v1 = d * (h[q][0] + w * v3), v2 = h[q][1] + w * v1; h[q][0] = 2 * v1 - h[q][0]; h[q][1] = 2 * v2 - h[q][1]; x[q] -= k * v1 + v2; }
                const double gi = gain.step(g); a[(size_t)i] = (float)(x[0] * gi); b[(size_t)i] = (float)(x[1] * gi); c[(size_t)i] = (float)ceil.step(ce);
                in = std::max(in, std::max(std::fabs(a[(size_t)i]), std::fabs(b[(size_t)i])));
            }
            const float* x[2] = {a.data(), b.data()}; float* y[2] = {oL + at, oR + at}; core.run(s, x, c.data(), y, m);
            for (int i = 0; i < m; i++) out = std::max(out, std::max(std::fabs(oL[at + i]), std::fabs(oR[at + i])));
        }
        if ((cnt += n) >= 1024) { cnt = 0; lastIn = in; lastOut = out; last = core.work; core.work = mlim::Work(); in = out = 0; seq++; }
    }
    void flushTiny() { for (auto& q : h) for (double& v : q) Processor::z(v); }
private:
    static double num(const Params& p, const char* k, double def, double lo, double hi) { const double v = p.nnNum(k, def); return v == v ? std::max(lo, std::min(hi, v)) : def; }
};

struct Limiter : Processor {
    enum Mode { Simple, Clip, Master };
    dyn::Lim simple; md::Clip clip; MasterLimiter master;
    explicit Limiter(RenderContext& c) : simple(c), clip(c), master(c.sampleRate) {}
    Mode mode() const { return p.is("mode", "master") ? Master : p.is("mode", "clip") ? Clip : Simple; }
    void ready() override { simple.p = p; clip.p = p; }
    void set(const JValue& np) override {
        const Mode was = mode(); Processor::set(np); simple.set(np); clip.set(np);
        if (was != Master && mode() == Master) master.clear();
    }
    void setNum(int idx, double v) override {
        const std::string& key = p.v.o[(size_t)idx].first; Processor::setNum(idx, v);
        for (Processor* q : {(Processor*)&simple, (Processor*)&clip}) { const int i = q->numIdx(key); if (i >= 0) q->setNum(i, v); }
    }
    int lookAhead() const override { switch (mode()) { case Master: return master.late(p); case Clip: return clip.lookAhead(); default: return simple.lookAhead(); } }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        switch (mode()) { case Master: master.process(p, L, R, oL, oR, n); break; case Clip: clip.process(L, R, oL, oR, n); break; default: simple.process(L, R, oL, oR, n); }
    }
    // in, out (peaks) and the lowest gain, as always. Master adds what each stage took, dB
    int drRead(float* o, uint32_t& seq) const override {
        switch (mode()) {
            case Master: { const auto& w = master.last; seq = master.seq; o[0] = master.lastIn; o[1] = master.lastOut; o[2] = (float)mlim::lin(w.level + w.tips + w.peaks + w.ceil); o[3] = w.level; o[4] = w.tips; o[5] = w.peaks; o[6] = w.ceil; return 7; }
            case Clip: { float t[3]; clip.drRead(t, seq); o[0] = t[1]; o[1] = t[2]; o[2] = (float)mlim::lin(-t[0]); return 3; }
            default: return simple.drRead(o, seq);
        }
    }
    std::vector<std::pair<std::string, double>> meters() const override {
        if (mode() == Simple) return simple.meters();
        float o[DR_MAX]; uint32_t s; drRead(o, s); return {{"i", o[0]}, {"o", o[1]}, {"g", o[2]}};
    }
    void flushTiny() override { if (mode() == Master) master.flushTiny(); else if (mode() == Clip) clip.flushTiny(); else simple.flushTiny(); }
};

}  // namespace al
