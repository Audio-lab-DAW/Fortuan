// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The Master Limiter (type `mlim`, 27 Dec 2026). The Limiter (`limit`, dev_dynamics.h) and the Clipper (`clip`, dev_md.h) stay as they were.
// Its numbers: gain (the push) and ceil, sty 0 Clean, 1 Punch, 2 Loud and between, rls -100 faster to 100 slower,
// lnk how much left and right move together (%, the body gets there twice as soon as the hits), ease (dB, a part of the song turned down before it is pushed),
// tp true peak, sub a low cut at 25 Hz, live the quick version for playing.
// lvl, tips, pks: the stages Level, Tips and Peaks, each on unless it says false. The Ceiling is always there.
// alg: whose sound. "own" or nothing is ours (limiter_core.h); "zita", "adclip" and "calf" are by others (limiter_algos.h). They take
// gain, ceil, tp, sub and ease, zita and calf rls too, and the Ceiling stands behind each of them, so nothing ever leaves above `ceil`.
// sty, lnk, live and the stage switches are for ours alone. No Mix: with the untouched sound beside it the ceiling would not hold.
// "velvet", "glass", "ember" and "flint" are our characters (limiter_char.h): body and snap apart, one engine, four dials each 0 to 100
// with 50 as the character is meant: smo (Smooth), snp (Snap), wrm (Warmth), bdy (Body). They take gain, ceil, tp, sub, ease, rls, live and the stage switches.
// chr: the character as a number, for a song whose sections have different ones (it moves like a dial, `alg` does not): 0 ours, 1 velvet,
// 2 glass, 3 ember, 4 flint; it rules over `alg` while it is there. both: the song has ours and a character in turn, so both run all the
// time, equally late, and a border is a fade of 12 ms.
#pragma once
#include <memory>
#include "device.h"
#include "kglide.h"
#include "limiter_algos.h"
#include "limiter_char.h"
#include "limiter_core.h"

namespace al {

// How it is listened to, never saved and never in an export (the app sends the number `ear` alone, live): 0 as it is, 1 Match: as loud as
// the sound that came in, so that sound is judged and not loudness, 2 Dry: the sound that came in, just as late. The louder a
// limiter makes a song the better it seems; K-weighting is not needed here, a high-pass at 100 Hz keeps deep bass from ruling
struct Ear {
    static constexpr size_t kSize = 1 << 15;
    std::vector<float> ring[2]; size_t pos = 0; double lowIn[2] = {}, lowOut[2] = {}, eIn = 0, eOut = 0, step, hp, slow, down, up; double dry = 0, turn = 1;
    explicit Ear(double sr) : step(1 / (.012 * sr)), hp(1 - std::exp(-628.3185307 / sr)), slow(1 / (3 * sr)), down(1 - std::exp(-1 / (.02 * sr))), up(1 - std::exp(-1 / (.12 * sr))) { for (auto& q : ring) q.assign(kSize, 0.f); }
    double match() const { return eIn > 1e-9 && eOut > 1e-9 ? std::max(.05, std::min(4., std::sqrt(eIn / eOut))) : 1; }
    void take(const float* L, const float* R, int n) { for (int i = 0; i < n; i++) { const size_t q = (pos + (size_t)i) & (kSize - 1); ring[0][q] = L[i]; ring[1][q] = R[i]; } }
    void give(float* L, float* R, int n, int late, int mode) {
        const double to = mode == 2 ? 1 : 0, want = mode ? match() : 1; const bool rest = !mode && dry == 0 && std::fabs(turn - 1) < 1e-5; if (rest) turn = 1;
        for (int i = 0; i < n; i++) {
            const size_t q = (pos + (size_t)i - (size_t)late) & (kSize - 1); const double d[2] = {ring[0][q], ring[1][q]}, o[2] = {L[i], R[i]}; double a = 0, b = 0;
            for (int c = 0; c < 2; c++) { lowIn[c] += hp * (d[c] - lowIn[c]); lowOut[c] += hp * (o[c] - lowOut[c]); a += (d[c] - lowIn[c]) * (d[c] - lowIn[c]); b += (o[c] - lowOut[c]) * (o[c] - lowOut[c]); }
            if (a > 1e-8) { eIn += slow * (a - eIn); eOut += slow * (b - eOut); }   // silence tells nothing
            if (rest) continue;
            dry += std::max(-step, std::min(step, to - dry)); turn += (want < turn ? down : up) * (want - turn);
            L[i] = (float)(o[0] * turn + (d[0] - o[0] * turn) * dry); R[i] = (float)(o[1] * turn + (d[1] - o[1] * turn) * dry);
        }
        pos = (pos + (size_t)n) & (kSize - 1);
        for (double* v : {lowIn, lowOut}) for (int c = 0; c < 2; c++) if (std::fabs(v[c]) < 1e-15) v[c] = 0;
    }
};

struct MasterLim : Processor {
    static constexpr int kBlock = 256;
    double sr; mlim::Core full, quick; const mlim::Core full0, quick0; mlim::Ceiling fin; const mlim::Ceiling fin0;
    std::unique_ptr<mlim::Algo> other[mlim::kAlgos]; int alg = -1, ran = -2; bool was = false;   // alg: -1 ours, 0.. by others, kChar.. a character
    static constexpr int kChar = 16; mlim::Char cfull, cquick; const mlim::Char cfull0, cquick0; mlim::Core lfull, lquick; const mlim::Core lfull0, lquick0; double sums[4] = {}; float body = 0, snap = 0;
    float mixTo = 0, mixNow = -1; int lastKind = 0; std::vector<float> pad[2], bo[2]; size_t padAt = 0;   // both: how much of the character is heard, the shorter way's delay line, ours
    KGlide gain, ceil; double h[2][2] = {}; std::vector<float> a, b, c, d, e;
    float in = 0, out = 0, lastIn = 0, lastOut = 0; int cnt = 0; uint32_t seq = 0; mlim::Work work, last; Ear ear;
    explicit MasterLim(RenderContext& ctx) : sr(ctx.sampleRate), ear(ctx.sampleRate), full(sr, false), quick(sr, true), full0(full), quick0(quick), fin0(make(sr)), cfull(sr, false), cquick(sr, true), cfull0(cfull), cquick0(cquick), lfull(sr, false, 3.5), lquick(sr, true), lfull0(lfull), lquick0(lquick), a(kBlock), b(kBlock), c(kBlock), d(kBlock), e(kBlock) {
        for (auto& q : pad) q.assign((size_t)std::max(1, std::max(std::abs(full.delay - cfull.delay - lfull.delay), std::abs(quick.delay - cquick.delay - lquick.delay))), 0.f); for (auto& q : bo) q.assign(kBlock, 0.f);
        fin = fin0; gain.rate(sr); ceil.rate(sr); for (int k = 0; k < mlim::kAlgos; k++) other[k] = mlim::makeAlgo(k, sr);
    }
    void ready() override { pick(); }
    void set(const JValue& np) override { Processor::set(np); pick(); }
    int lookAhead() const override { if (two()) return p.truthy("live") ? std::max(quick.delay, cquick.delay + lquick.delay) : std::max(full.delay, cfull.delay + lfull.delay); const int alg = now(); return alg >= kChar ? (p.truthy("live") ? cquick.delay + lquick.delay : cfull.delay + lfull.delay) : alg >= 0 ? other[alg]->delay + fin.delay : p.truthy("live") ? quick.delay : full.delay; }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        ear.take(L, R, n);
        const bool live = p.truthy("live"), sub = p.truthy("sub"), pair = two();
        const int alg = now(); if (alg >= kChar) lastKind = alg - kChar;
        if (pair != wasPair) { if (ran != -2) clear(); ran = alg; was = live; wasPair = pair; mixNow = -1; }
        mixTo = alg >= kChar ? 1.f : 0.f; if (mixNow < 0) mixNow = mixTo;
        if (pair) { if (live != was) clear(); ran = alg; was = live; }
        else if (ran != alg || ((alg < 0 || alg >= kChar) && live != was)) { if (ran != -2 && !(ran >= kChar && alg >= kChar && live == was)) clear(); ran = alg; was = live; }   // from character to character nothing is thrown away
        mlim::Core& core = live ? quick : full; mlim::Char& chr = live ? cquick : cfull; mlim::Core& lim = live ? lquick : lfull;
        mlim::Set s; s.style(num("sty", 1, 0, 2), num("rls", 0, -100, 100) / 100); s.linkHits = num("lnk", 50, 0, 100) / 100; s.linkBody = std::min(1., 2 * s.linkHits);
        const mlim::Tone tone = mlim::kind(alg >= kChar ? alg - kChar : pair ? lastKind : 0).tone(num("smo", 50, 0, 100), num("snp", 50, 0, 100), num("wrm", 50, 0, 100), num("bdy", 50, 0, 100), s.rel);
        mlim::Set own = s;
        if (alg >= kChar || pair) { s.style(tone.sty, num("rls", 0, -100, 100) / 100); s.tips = tone.tips; s.peaks = tone.peaks; s.linkHits = s.linkBody = 1; }   // the limiter behind a character: its style, left and right as one
        for (mlim::Set* q : {&s, &own}) { q->tp = p.notFalse("tp"); q->lvl = p.notFalse("lvl"); q->tip = p.notFalse("tips"); q->pks = p.notFalse("pks"); }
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
            if (pair) {
                float* o[2] = {bo[0].data(), bo[1].data()}; core.run(own, x, c.data(), o, m);
                float* t[2] = {d.data(), e.data()}; chr.run(tone, x, c.data(), t, m); const float* u[2] = {d.data(), e.data()}; lim.run(s, u, c.data(), y, m);
                const int late = core.delay - chr.delay - lim.delay; const size_t len = (size_t)std::abs(late); const float step = (float)(1 / (.012 * sr));
                for (int i = 0; i < m; i++) {
                    if (len) { for (int q = 0; q < 2; q++) { float& w = late > 0 ? y[q][i] : o[q][i]; std::swap(w, pad[q][padAt]); } padAt = (padAt + 1) % len; }
                    mixNow += std::max(-step, std::min(step, mixTo - mixNow));
                    for (int q = 0; q < 2; q++) y[q][i] = o[q][i] + (y[q][i] - o[q][i]) * mixNow;
                }
                (alg >= kChar ? core.work : lim.work) = mlim::Work();   // the one that is not heard is not told of
            }
            else if (alg < 0) core.run(s, x, c.data(), y, m);
            else if (alg >= kChar) { float* t[2] = {d.data(), e.data()}; chr.run(tone, x, c.data(), t, m); const float* u[2] = {d.data(), e.data()}; lim.run(s, u, c.data(), y, m); }
            else {
                float* t[2] = {d.data(), e.data()}; other[alg]->run(s, x, c.data(), t, m); const double aim = other[alg]->aim;
                for (int i = 0; i < m; i++) { const double z[2] = {d[(size_t)i], e[(size_t)i]}; fin.step(c[(size_t)i], s.tp, z, &y[0][i], &y[1][i], s.tp ? aim : .9995); }
            }
            for (int i = 0; i < m; i++) out = std::max(out, std::max(std::fabs(oL[at + i]), std::fabs(oR[at + i])));
        }
        ear.give(oL, oR, n, lookAhead(), (int)num("ear", 0, 0, 2));
        // what each stage took. Another algorithm's work stands at the stage it is most like
        if (alg >= kChar) { mlim::Work& q = lim.work; work.level = std::min(work.level, q.level); work.tips = std::min(work.tips, q.tips); work.peaks = std::min(work.peaks, q.peaks); work.ceil = std::min(work.ceil, q.ceil); q = mlim::Work(); for (int k = 0; k < 4; k++) { sums[k] += chr.sum[k]; chr.sum[k] = 0; } }
        else if (alg < 0) { const mlim::Work& q = core.work; work.level = std::min(work.level, q.level); work.tips = std::min(work.tips, q.tips); work.peaks = std::min(work.peaks, q.peaks); work.ceil = std::min(work.ceil, q.ceil); core.work = mlim::Work(); }
        else { mlim::Algo& o = *other[alg]; float& to = o.stage == 1 ? work.tips : o.stage == 2 ? work.peaks : work.level; to = std::min(to, (float)mlim::db(o.least)); o.least = 1; work.ceil = std::min(work.ceil, (float)mlim::db(fin.least)); fin.least = 1; }
        if ((cnt += n) >= 1024) {
            // a character: how much louder or softer body and snap leave than they came (0 where there is none)
            body = sums[0] > 1e-12 ? (float)(4.342944819 * std::log((sums[1] + 1e-30) / sums[0])) : 0; snap = sums[2] > 1e-12 ? (float)(4.342944819 * std::log((sums[3] + 1e-30) / sums[2])) : 0; for (double& v : sums) v = 0;
            cnt = 0; lastIn = in; lastOut = out; last = work; work = mlim::Work(); in = out = 0; seq++; }
    }
    // in, out (peaks), the lowest gain, then what Level, Tips, Peaks and the Ceiling took, dB; then, for a character, how the body
    // and how the snaps leave against how they came, dB (before the stages); last, what Match turns it by, dB
    int drRead(float* o, uint32_t& sq) const override {
        sq = seq; o[0] = lastIn; o[1] = lastOut; o[2] = (float)mlim::lin(last.level + last.tips + last.peaks + last.ceil); o[3] = last.level; o[4] = last.tips; o[5] = last.peaks; o[6] = last.ceil; o[7] = std::max(-60.f, body); o[8] = std::max(-60.f, snap); o[9] = (float)mlim::db(ear.match()); return 10;
    }
    std::vector<std::pair<std::string, double>> meters() const override { float o[DR_MAX]; uint32_t q; drRead(o, q); return {{"i", o[0]}, {"o", o[1]}, {"g", o[2]}}; }
    void flushTiny() override { for (auto& q : h) for (double& v : q) z(v); cfull.tidy(); cquick.tidy(); }
private:
    bool wasPair = false;
    int now() const { const double v = p.nnNum("chr", -1); return v >= 0 && v < 5 && (alg < 0 || alg >= kChar) ? (v < .5 ? -1 : kChar + (int)(v - .5)) : alg; }
    bool two() const { return p.truthy("both") && (alg < 0 || alg >= kChar); }
    static mlim::Ceiling make(double sr) { mlim::Ceiling q; q.init(sr); return q; }
    void pick() { alg = -1; const JValue& v = p.at("alg"); if (v.t == JValue::String) { alg = mlim::algoOf(v.s.c_str()); const int k = mlim::kindOf(v.s.c_str()); if (k >= 0) alg = kChar + k; } }
    void clear() { full = full0; quick = quick0; fin = fin0; cfull = cfull0; cquick = cquick0; lfull = lfull0; lquick = lquick0; for (auto& q : pad) std::fill(q.begin(), q.end(), 0.f); padAt = 0; for (auto& o : other) o->clear(); }   // copies into what is there: nothing is allocated
    double num(const char* k, double def, double lo, double hi) const { const double v = p.nnNum(k, def); return v == v ? std::max(lo, std::min(hi, v)) : def; }
};

// The Simple Limiter (type `slim`, 28 Dec 2026), for tracks: the first and the last stage of the big one, 2 ms late, light enough for
// every track. gain (the push), ceil, rls -100 faster to 100 slower, tp true peak (on unless it says false).
struct SimpleLim : Processor {
    static constexpr int kBlock = 256;
    double sr; mlim::Core core; KGlide gain, ceil; std::vector<float> a, b, c;
    float in = 0, out = 0, lastIn = 0, lastOut = 0, least = 0; int cnt = 0; uint32_t seq = 0;
    explicit SimpleLim(RenderContext& ctx) : sr(ctx.sampleRate), core(sr, true), a(kBlock), b(kBlock), c(kBlock) { gain.rate(sr); ceil.rate(sr); }
    int lookAhead() const override { return core.delay; }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        mlim::Set s; s.style(0, num("rls", 0, -100, 100) / 100); s.light = true; s.tp = p.notFalse("tp");
        const double g = mlim::lin(num("gain", 0, -24, 24)), ce = mlim::lin(num("ceil", -1, -24, 0));
        for (int at = 0; at < n; at += kBlock) {
            const int m = std::min(kBlock, n - at);
            for (int i = 0; i < m; i++) {
                const double gi = gain.step(g); a[(size_t)i] = (float)(L[at + i] * gi); b[(size_t)i] = (float)(R[at + i] * gi); c[(size_t)i] = (float)ceil.step(ce);
                in = std::max(in, std::max(std::fabs(a[(size_t)i]), std::fabs(b[(size_t)i])));
            }
            const float* x[2] = {a.data(), b.data()}; float* y[2] = {oL + at, oR + at}; core.run(s, x, c.data(), y, m);
            for (int i = 0; i < m; i++) out = std::max(out, std::max(std::fabs(oL[at + i]), std::fabs(oR[at + i])));
        }
        if ((cnt += n) >= 1024) { cnt = 0; lastIn = in; lastOut = out; least = core.work.level + core.work.ceil; core.work = mlim::Work(); in = out = 0; seq++; }
    }
    int drRead(float* o, uint32_t& sq) const override { sq = seq; o[0] = lastIn; o[1] = lastOut; o[2] = (float)mlim::lin(least); return 3; }   // in, out (peaks), the lowest gain
    std::vector<std::pair<std::string, double>> meters() const override { return {{"i", lastIn}, {"o", lastOut}, {"g", mlim::lin(least)}}; }
    void flushTiny() override {}   // the sound stands in delay lines alone, the gain stops at 0 by itself
private:
    double num(const char* k, double def, double lo, double hi) const { const double v = p.nnNum(k, def); return v == v ? std::max(lo, std::min(hi, v)) : def; }
};

}  // namespace al
