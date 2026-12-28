// Distort ('heat', the third way of Saturate, 28 Dec 2026): squash, then heat, then a broad tone, in the order people chain them.
//
//   Squash   one very fast compressor for both sides (1.2 ms to grab, 140 or 700 ms to let go): threshold and ratio go together.
//   Heat     five metals: a curve of sat_curves.h between two shelves that undo each other, so a metal bends the lows or the highs
//            more than the rest without changing the tone at rest. Antiderivative (ADAA) and four times the rate as the standard,
//            twice in the light form (p._sq 'classic' or 'eco').
//   Clean lows   what lies under 130 Hz goes round both. The split is always there (Linkwitz-Riley, its two halves add up flat),
//            so the switch only moves a gain and nothing jumps.
//   Loudness the curve and the squash turned up make a sound louder. How much, for a sound at -18 dB, is worked out from the settings
//            alone (level()) and taken off again, so an export is what was heard and a dial changes the sound, not the volume.
//   Mix      the dry sound takes the same turn of phase, so the two add up in step.
#pragma once
#include <cmath>
#include <string>
#include "../../dsp/al_biquad.h"
#include "../../dsp/al_halfband.h"
#include "../../dsp/al_sat.h"
#include "../../dsp/al_smooth.h"
#include "device.h"
#include "sat_curves.h"

namespace al {
namespace heat {

struct Metal { int curve; double bias, preF, preDb, postDb, lpHz; bool high; };   // preF: the corner of the shelf before the curve; postDb: the one after it
inline const Metal& metal(int i) {
    static const Metal M[5] = {
        {0, 0, 200, 0, 0, 20000, false},          // Clay: an even, soft bend
        {0, .32, 110, 5, -5, 20000, false},       // Iron: the lows bend first, a little uneven, as a transformer does
        {3, 0, 7000, 0, -5, 20000, true},         // Copper: bends early and slowly, and rounds the top off
        {2, 0, 3500, 6, -6, 20000, true},         // Glass: clean for long, then hard, the highs first
        {5, .35, 900, 3, -3, 7500, false}};       // Coal: uneven and dark
    return M[i < 0 ? 0 : i > 4 ? 4 : i];
}
inline int metalOf(const std::string& s) { static const char* const N[5] = {"clay", "iron", "copper", "glass", "coal"}; for (int i = 0; i < 5; i++) if (s == N[i]) return i; return 0; }
inline double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline double db2g(double d) { return std::exp(d * 0.11512925464970229); }
inline double driveOf(double heat01) { return heat01 <= 0 ? 0 : db2g(-24 + 57 * std::sqrt(heat01)); }   // what goes into the curve; 0: the curve is out
inline double squashDb(double levelDb, double sq) { const double th = -4 - 34 * sq, ov = levelDb - th; return ov > 0 ? -ov * (1 - 1 / (1 + 14 * sq)) : 0; }
// the gain that gives a noise of -18 dB (the squash hears it at about -12) back its loudness after squash and curve
inline double level(int m, double drive, double bias, double sq) {
    const double rms = .126, s = db2g(squashDb(-12, sq)); double a = 0, b = 0, w = 0;
    for (int i = -20; i <= 20; i++) { const double z = i * .2, p = std::exp(-z * z / 2), x = z * rms * s, y = drive > 0 ? sat::fN(m, x * drive + bias) : x; a += p * y; b += p * y * y; w += p; }
    a /= w; b /= w; return rms / std::sqrt(std::max(1e-9, b - a * a));
}

struct Bq { double z1 = 0, z2 = 0; double run(const double* c, double x) { const double y = c[0] * x + z1; z1 = c[1] * x - c[3] * y + z2; z2 = c[2] * x - c[4] * y; return y; } };
// five numbers of a filter that go to new ones in steps: every filter on the way is a stable one (the two poles' triangle has no dents)
struct Co { double c[5] = {1, 0, 0, 0, 0}, t[5] = {1, 0, 0, 0, 0}; bool mv = false;
    void to(const dsp::Biquad& b, bool snap) { b.coefs(t); mv = true; if (snap) { for (int i = 0; i < 5; i++) c[i] = t[i]; mv = false; } }
    void step(double k) { if (!mv) return; double d = 0; for (int i = 0; i < 5; i++) { c[i] += (t[i] - c[i]) * k; d = std::max(d, std::fabs(t[i] - c[i])); } if (d < 1e-9) { for (int i = 0; i < 5; i++) c[i] = t[i]; mv = false; } } };

struct Heat : Processor {
    bool ownGain() const override { return true; }
    const double sr;
    struct Ad { double x = 0, F = 0; double tick(int m, double u) { const double G = sat::FN(m, u), d = u - x; const double y = d > 1e-5 || d < -1e-5 ? (G - F) / d : sat::fN(m, .5 * (u + x)); x = u; F = G; return y; } };
    struct Side { Bq lo[2], hi[2], pre, post, lp, t[3]; dsp::Os24 os; Ad a, o; dsp::AdaaFlat flat; dsp::Os24 through, dry; double dx = 0, dy = 0; } ch[2];
    double cLo[5], cHi[5]; Co pre, post, lp, tone[3];
    dsp::Smoother drive, bias, sq, lows, make, mix, out, clean;    // clean: 1 while Heat is 0 and the sound goes past the curve
    int m = 0, pm = 0, os = 4; double xf = 0, xs, env = 0, gr = 1, aT, aF, aS, dc, kc; bool slow = false, dirty = true, first = true;
    explicit Heat(RenderContext& c) : sr(c.sampleRate) {
        for (dsp::Smoother* s : {&drive, &bias, &sq, &lows, &make, &mix, &out, &clean}) s->setTime(s == &sq || s == &make ? 25 : 10, sr);
        dsp::Biquad::lowpass(130, .7071067811865476, sr).coefs(cLo); dsp::Biquad::highpass(130, .7071067811865476, sr).coefs(cHi);
        aT = 1 - std::exp(-1 / (.0012 * sr)); aF = 1 - std::exp(-1 / (.14 * sr)); aS = 1 - std::exp(-1 / (.7 * sr)); dc = 1 - 2 * M_PI * 8 / sr; xs = 1 / (.012 * sr); kc = 1 - std::exp(-1 / (.012 * sr));
    }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    void targets() {
        auto num = [&](const char* k, double d, double a, double b) { const double v = p.nnNum(k, d); return std::isfinite(v) ? cl(v, a, b) : d; };
        const JValue& q = p.at("_sq"); const int was = os; os = q.t == JValue::String && (q.s == "classic" || q.s == "eco") ? 2 : 4;
        if (was != os && !first) for (auto& s : ch) { s.os = dsp::Os24(); s.through = dsp::Os24(); s.dry = dsp::Os24(); s.flat.reset(); }
        const int nm = metalOf(p.orStr("metal", "clay")); const Metal& M = metal(nm); slow = p.is("rel", "slow");
        const double h = num("heat", 40, 0, 100) / 100, s = num("squash", 20, 0, 100) / 100, d = driveOf(h), b = h > 0 ? M.bias : 0;
        drive.set(d); bias.set(b); clean.set(h <= 0); sq.set(s); lows.set(p.truthy("lows")); make.set(level(M.curve, d, b, s) * (1 + (M.bias > 0 ? .22 : 0) * std::min(1.0, h * 1.5))); mix.set(num("mix", 100, 0, 100) / 100);
        out.set(db2g(num("out", 0, -24, 24)) * std::pow(10.0, cl(p.orNum("og", 0), -60, 60) / 20));
        const double e = std::min(1.0, h * 4), top = .45 * sr;   // the shelves come in with the heat
        auto shelf = [&](double f, double g, bool hi) { return hi ? dsp::Biquad::highShelf(std::min(f, top), .7, g, sr) : dsp::Biquad::lowShelf(std::min(f, top), .7, g, sr); };
        pre.to(shelf(M.preF, M.preDb * e, M.high), first); post.to(shelf(M.preF, M.postDb * e, M.high), first);
        lp.to(dsp::Biquad::lowpass(std::min(top, std::exp(std::log(20000.0) + (std::log(M.lpHz) - std::log(20000.0)) * e)), .7071067811865476, sr), first); lpOn = M.lpHz < 19999 && h > 0;
        tone[0].to(shelf(160, num("low", 0, -12, 12), false), first); tone[1].to(dsp::Biquad::bell(1100, .6, num("mid", 0, -12, 12), sr), first); tone[2].to(shelf(4500, num("high", 0, -12, 12), true), first);
        if (first) { m = pm = nm; for (dsp::Smoother* v : {&drive, &bias, &sq, &lows, &make, &mix, &out, &clean}) v->snap(v->target); lpg = lpOn; for (auto& c : ch) c.a.F = sat::FN(M.curve, 0); }
        else if (nm != m) { pm = m; m = nm; xf = 1; for (auto& c : ch) { c.o = c.a; c.a.F = sat::FN(M.curve, c.a.x); } }
        first = false;
    }
    bool lpOn = false; double lpg = 0;
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty) { targets(); dirty = false; }
        if (!R) R = L;
        const int cv = metal(m).curve, co = metal(pm).curve;
        double dr = 0, gT = gr;
        for (int i = 0; i < n; i++) {
            for (Co* c : {&pre, &post, &lp, &tone[0], &tone[1], &tone[2]}) c->step(kc);
            const double d = drive.tick(), b = bias.tick(), s = sq.tick(), lw = lows.tick(), mk = make.tick(), mx = mix.tick(), og = out.tick(), cn = clean.tick(), in[2] = {L[i], R[i]};
            double lo[2], hi[2];
            for (int k = 0; k < 2; k++) { Side& S = ch[k]; lo[k] = S.lo[1].run(cLo, S.lo[0].run(cLo, in[k])); hi[k] = S.hi[1].run(cHi, S.hi[0].run(cHi, in[k])); }
            // the squash hears what it squashes; its gain is worked out in decibels
            const double pk = std::max(std::fabs(hi[0] + lo[0] * (1 - lw)), std::fabs(hi[1] + lo[1] * (1 - lw)));
            env += (pk - env) * (pk > env ? aT : slow ? aS : aF); if (env < 1e-9) env = 0;
            gT = s > 1e-5 && env > 1e-5 ? db2g(squashDb(8.685889638 * std::log(env), s)) : 1; gr += (gT - gr) * .08;
            if (xf > 0) { xf -= xs; if (xf < 0) xf = 0; }
            lpg += ((lpOn ? 1.0 : 0.0) - lpg) * xs * 3;
            for (int k = 0; k < 2; k++) {
                Side& S = ch[k]; const double low = lo[k], x0 = S.pre.run(pre.c, (hi[k] + low * (1 - lw)) * gr);
                double u[4]; S.os.up(os, x0, u); const double lin = 1 - cn;
                for (int j = 0; j < os; j++) {
                    const double v = u[j] * d + b; double y = S.a.tick(cv, v); if (xf > 0) y += (S.o.tick(co, v) - y) * xf;
                    u[j] = S.flat.tick(y) * lin + u[j] * cn;
                    if (const double a = std::fabs(v - b); a > dr) dr = a;
                }
                double y = S.os.down(os, u); const double w0 = y - S.dx + dc * S.dy; S.dx = y; S.dy = std::fabs(w0) < 1e-30 ? 0 : w0;
                double w = S.post.run(post.c, S.dy); const double wl = S.lp.run(lp.c, w); w += (wl - w) * lpg; w *= mk;
                const double pl = S.through.phase(os, low * lw), dry = S.dry.phase(os, lo[k] + hi[k]);
                w += pl; for (int t = 0; t < 3; t++) w = S.t[t].run(tone[t].c, w);
                const double z = (dry + (w - dry) * mx) * og; (k ? oR : oL)[i] = (float)z;
                w1 = std::max(w1, (float)std::fabs(in[k])); w2 = std::max(w2, (float)std::fabs(z));
            }
            w3 = std::min(w3, (float)gr);
        }
        wd = std::max(wd, (float)dr);
        if ((cnt += n) >= 512) { r[0] = w1; r[1] = w2; r[2] = 1 - w3; r[3] = wd; w1 = w2 = wd = 0; w3 = 1; cnt = 0; seq_++; }
        if (!std::isfinite(oL[n ? n - 1 : 0]) || !std::isfinite(oR[n ? n - 1 : 0])) { for (auto& c : ch) { c = Side(); c.a.F = sat::FN(cv, 0); } env = 0; gr = 1; for (int i = 0; i < n; i++) oL[i] = oR[i] = 0; }
    }
    void flushTiny() override { for (auto& c : ch) { c.os.flushAll(); c.through.flushAll(); c.dry.flushAll(); c.flat.flushAll(); for (Bq* q : {&c.lo[0], &c.lo[1], &c.hi[0], &c.hi[1], &c.pre, &c.post, &c.lp, &c.t[0], &c.t[1], &c.t[2]}) { if (std::fabs(q->z1) < 1e-30) q->z1 = 0; if (std::fabs(q->z2) < 1e-30) q->z2 = 0; } } }
    // for the picture and the Mixer's sign: the loudest in and out, how far the squash held it back (0 to 1), how hard it went into the curve
    float r[4] = {0, 0, 0, 0}, w1 = 0, w2 = 0, w3 = 1, wd = 0; int cnt = 0; uint32_t seq_ = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; for (int i = 0; i < 4; i++) o[i] = r[i]; return 4; }
};

}  // namespace heat
}  // namespace al
