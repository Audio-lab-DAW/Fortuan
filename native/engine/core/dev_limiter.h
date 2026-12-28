// The Master Limiter (type `mlim`, 27 Dec 2026). The Limiter (`limit`, dev_dynamics.h) and the Clipper (`clip`, dev_md.h) stay as they were.
// Its numbers: gain (the push) and ceil, sty 0 Clean, 1 Punch, 2 Loud and between, rls -100 faster to 100 slower,
// lnk and lnb how much left and right move together (hits, body, %), ease (dB, a part of the song turned down before it is pushed),
// tp true peak, sub a low cut at 25 Hz, live the quick version for playing.
// lvl, tips, pks: the stages Level, Tips and Peaks, each on unless it says false. The Ceiling is always there.
// alg: whose sound. "own" or nothing is ours (limiter_core.h); "zita", "adclip" and "calf" are by others (limiter_algos.h). They take
// gain, ceil, tp, sub and ease, zita and calf rls too, and the Ceiling stands behind each of them, so nothing ever leaves above `ceil`.
// sty, lnk, lnb, live and the stage switches are for ours alone. No Mix: with the untouched sound beside it the ceiling would not hold.
#pragma once
#include <memory>
#include "device.h"
#include "kglide.h"
#include "limiter_algos.h"
#include "limiter_core.h"

namespace al {

struct MasterLim : Processor {
    static constexpr int kBlock = 256;
    double sr; mlim::Core full, quick; const mlim::Core full0, quick0; mlim::Ceiling fin; const mlim::Ceiling fin0;
    std::unique_ptr<mlim::Algo> other[mlim::kAlgos]; int alg = -1, ran = -2; bool was = false;
    KGlide gain, ceil; double h[2][2] = {}; std::vector<float> a, b, c, d, e;
    float in = 0, out = 0, lastIn = 0, lastOut = 0; int cnt = 0; uint32_t seq = 0; mlim::Work work, last;
    explicit MasterLim(RenderContext& ctx) : sr(ctx.sampleRate), full(sr, false), quick(sr, true), full0(full), quick0(quick), fin0(make(sr)), a(kBlock), b(kBlock), c(kBlock), d(kBlock), e(kBlock) {
        fin = fin0; gain.rate(sr); ceil.rate(sr); for (int k = 0; k < mlim::kAlgos; k++) other[k] = mlim::makeAlgo(k, sr);
    }
    void ready() override { pick(); }
    void set(const JValue& np) override { Processor::set(np); pick(); }
    int lookAhead() const override { return alg >= 0 ? other[alg]->delay + fin.delay : p.truthy("live") ? quick.delay : full.delay; }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        const bool live = p.truthy("live"), sub = p.truthy("sub");
        if (ran != alg || (alg < 0 && live != was)) { if (ran != -2) clear(); ran = alg; was = live; }
        mlim::Core& core = live ? quick : full;
        mlim::Set s; s.style(num("sty", 1, 0, 2), num("rls", 0, -100, 100) / 100); s.linkHits = num("lnk", 50, 0, 100) / 100; s.linkBody = num("lnb", 100, 0, 100) / 100;
        s.tp = p.notFalse("tp"); s.lvl = p.notFalse("lvl"); s.tip = p.notFalse("tips"); s.pks = p.notFalse("pks");
        const double g = mlim::lin(num("gain", 0, -24, 24) + num("ease", 0, -24, 0)), ce = mlim::lin(num("ceil", -1, -24, 0));
        const double w = std::tan(3.14159265358979 * 25 / sr), k = 1.4142135623731, dn = 1 / (1 + w * (w + k));   // the low cut
        for (int at = 0; at < n; at += kBlock) {
            const int m = std::min(kBlock, n - at);
            for (int i = 0; i < m; i++) {
                double x[2] = {L[at + i], R[at + i]};
                if (sub) for (int q = 0; q < 2; q++) { const double v3 = x[q] - h[q][1], v1 = dn * (h[q][0] + w * v3), v2 = h[q][1] + w * v1; h[q][0] = 2 * v1 - h[q][0]; h[q][1] = 2 * v2 - h[q][1]; x[q] -= k * v1 + v2; }
                const double gi = gain.step(g); a[(size_t)i] = (float)(x[0] * gi); b[(size_t)i] = (float)(x[1] * gi); c[(size_t)i] = (float)ceil.step(ce);
                in = std::max(in, std::max(std::fabs(a[(size_t)i]), std::fabs(b[(size_t)i])));
            }
            const float* x[2] = {a.data(), b.data()}; float* y[2] = {oL + at, oR + at};
            if (alg < 0) core.run(s, x, c.data(), y, m);
            else {
                float* t[2] = {d.data(), e.data()}; other[alg]->run(s, x, c.data(), t, m); const double aim = other[alg]->aim;
                for (int i = 0; i < m; i++) { const double z[2] = {d[(size_t)i], e[(size_t)i]}; fin.step(c[(size_t)i], s.tp, z, &y[0][i], &y[1][i], s.tp ? aim : .9995); }
            }
            for (int i = 0; i < m; i++) out = std::max(out, std::max(std::fabs(oL[at + i]), std::fabs(oR[at + i])));
        }
        // what each stage took. Another algorithm's work stands at the stage it is most like
        if (alg < 0) { const mlim::Work& q = core.work; work.level = std::min(work.level, q.level); work.tips = std::min(work.tips, q.tips); work.peaks = std::min(work.peaks, q.peaks); work.ceil = std::min(work.ceil, q.ceil); core.work = mlim::Work(); }
        else { mlim::Algo& o = *other[alg]; float& to = o.stage == 1 ? work.tips : o.stage == 2 ? work.peaks : work.level; to = std::min(to, (float)mlim::db(o.least)); o.least = 1; work.ceil = std::min(work.ceil, (float)mlim::db(fin.least)); fin.least = 1; }
        if ((cnt += n) >= 1024) { cnt = 0; lastIn = in; lastOut = out; last = work; work = mlim::Work(); in = out = 0; seq++; }
    }
    // in, out (peaks), the lowest gain, then what Level, Tips, Peaks and the Ceiling took, dB
    int drRead(float* o, uint32_t& sq) const override {
        sq = seq; o[0] = lastIn; o[1] = lastOut; o[2] = (float)mlim::lin(last.level + last.tips + last.peaks + last.ceil); o[3] = last.level; o[4] = last.tips; o[5] = last.peaks; o[6] = last.ceil; return 7;
    }
    std::vector<std::pair<std::string, double>> meters() const override { float o[DR_MAX]; uint32_t q; drRead(o, q); return {{"i", o[0]}, {"o", o[1]}, {"g", o[2]}}; }
    void flushTiny() override { for (auto& q : h) for (double& v : q) z(v); }
private:
    static mlim::Ceiling make(double sr) { mlim::Ceiling q; q.init(sr); return q; }
    void pick() { alg = -1; const JValue& v = p.at("alg"); if (v.t == JValue::String) alg = mlim::algoOf(v.s.c_str()); }
    void clear() { full = full0; quick = quick0; fin = fin0; for (auto& o : other) o->clear(); }   // copies into what is there: nothing is allocated
    double num(const char* k, double def, double lo, double hi) const { const double v = p.nnNum(k, def); return v == v ? std::max(lo, std::min(hi, v)) : def; }
};

}  // namespace al
