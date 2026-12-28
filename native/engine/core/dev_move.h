// Move ('move', the third way of Shaper, 28 Dec 2026): one mover drives a filter, a phaser, the sides and the level together.
//
//   The mover   a wave, eight steps, the loudness of the sound, its hits (each throws it to the other end) or chance. It runs from -1
//               to 1, by the song's place (chance too: from the number of the step and nothing else), so an export is what was heard.
//   Filter      four poles as two state-variable filters (they keep their level and stay stable while the cut-off moves), three
//               octaves to both sides of Frequency at 100 %.
//   Phaser      six all-passes with a little feedback: three gaps at .27, 1 and 3.7 times its middle.
//   Sides       equal power. Level: from full down to nothing at the mover's low end.
//   Warmth      a soft curve at twice the rate (antiderivative, sat_curves.h), its loudness taken off again.
//   Opposite    the right side's filter and phaser move the other way.
// Coefficients are worked out every 16 frames and run in a straight line between.
#pragma once
#include <cmath>
#include <string>
#include "../../dsp/al_halfband.h"
#include "../../dsp/al_sat.h"
#include "../../dsp/al_smooth.h"
#include "device.h"
#include "sat_curves.h"

namespace al {
namespace move {

constexpr double kNote[8] = {.25, 1. / 3, .5, .75, 1, 2, 4, 8};
inline double cl(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline double noteBeats(const std::string& s) { static const char* const N[8] = {"1/16", "1/8T", "1/8", "1/8d", "1/4", "1/2", "1", "2"}; for (int i = 0; i < 8; i++) if (s == N[i]) return kNote[i]; return 1; }
inline double chance(long long st) { uint32_t h = (uint32_t)st * 2654435761u + 0x9E3779B9u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return h / 4294967296.0; }

struct Move : Processor {
    RenderContext& c; const double sr;
    enum { Wave, Steps, Loud, Hits, Chance }; int drv = 0; double note = 1, swing = 0, edge = .7, pat[8]; bool opp = false, first = true, dirty = true;
    dsp::Smoother fil, pha, pan, vol, freq, res, warm, opps;
    double m = 0, mk = 0, tg = 1, env = 0, top = 1e-4, hf = 0, hs = 0; int hw = 0, at = 0;
    struct Lin { double v = 0, s = 0, t = 0; void to(double x, bool snap) { v = t; t = x; if (snap) v = t; s = (t - v) / 16; } double tick() { return v += s; } };
    struct Side { double z[4] = {0, 0, 0, 0}, ap[6] = {0, 0, 0, 0, 0, 0}, fb = 0; Lin g, a; dsp::Half u, d; double ax = 0, aF = 0; dsp::AdaaFlat flat; } ch[2];
    double kF, kS, kL, eA, eR, hA, hR, hB, forget;
    explicit Move(RenderContext& cx) : c(cx), sr(cx.sampleRate) {
        for (dsp::Smoother* s : {&fil, &pha, &pan, &vol, &freq, &res, &warm, &opps}) s->setTime(12, sr);
        auto k = [&](double ms) { return 1 - std::exp(-1 / (ms * .001 * sr)); }; eA = k(4); eR = k(130); hA = k(1); hR = k(40); hB = k(90); forget = std::exp(-1 / (6 * sr)); kF = k(1.5); kS = kL = kF;
        for (double& v : pat) v = .5;
    }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    void targets() {
        auto num = [&](const char* k, double d, double a, double b) { const double v = p.nnNum(k, d); return std::isfinite(v) ? cl(v, a, b) : d; };
        const std::string d = p.orStr("drv", "wave"); drv = d == "steps" ? Steps : d == "loud" ? Loud : d == "hits" ? Hits : d == "chance" ? Chance : Wave;
        note = noteBeats(p.orStr("rate", "1/4")); swing = num("swing", 0, 0, 100) / 300; edge = num("edge", 70, 0, 100) / 100; kS = 1 - std::exp(-1 / ((1.5 + edge * edge * 90) * .001 * sr));
        static const char* const K[8] = {"s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8"}; static const double D[8] = {100, 20, 70, 20, 100, 40, 10, 60};
        for (int i = 0; i < 8; i++) pat[i] = num(K[i], D[i], 0, 100) / 100;
        fil.set(num("fil", 55, 0, 100) / 100); pha.set(num("pha", 0, 0, 100) / 100); pan.set(num("pan", 35, 0, 100) / 100); vol.set(num("vol", 0, 0, 100) / 100);
        freq.set(std::log(num("freq", 1300, 80, 12500))); res.set(num("res", 30, 0, 100) / 100); warm.set(num("warm", 20, 0, 100) / 100); opps.set(p.truthy("opp") ? 1 : 0);
        if (first) { for (dsp::Smoother* s : {&fil, &pha, &pan, &vol, &freq, &res, &warm, &opps}) s->snap(s->target); for (auto& s : ch) s.aF = sat::FN(0, 0); }
    }
    double tanAt(double f) const { return std::tan(M_PI * cl(f, 20, sr * .45) / sr); }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty) { targets(); dirty = false; }
        if (!R) R = L;
        const double bpm = double(c.bpm) > 1 ? double(c.bpm) : 120, bpf = bpm / 60 / sr, b0 = double(c.beat0) + (winStart + winOff) * bpf;
        const double fast = std::min(1.0, kF * (1 + 0)), glide = drv == Wave ? kF : kS; (void)fast;
        for (int i = 0; i < n; i++) {
            const double x0 = L[i], x1 = R[i], mono = .5 * (x0 + x1), a = std::fabs(mono);
            env += (a - env) * (a > env ? eA : eR); top = std::max(std::max(top * forget, 1e-4), env);
            hf += (a - hf) * (a > hf ? hA : hR); const bool hit = hw <= 0 && hf > hs * 1.7 + .012; hs += (hf - hs) * hB; if (hit) { hw = (int)(.09 * sr); tg = -tg; } else if (hw > 0) hw--;
            const double beat = b0 + i * bpf, two = std::floor(beat / (2 * note) + 1e-9), q0 = beat / note - two * 2, sw = 1 + swing, u = q0 < sw ? q0 / sw : 1 + (q0 - sw) / (1 - swing); const long long st = (long long)two * 2 + (u >= 1);
            double q;
            switch (drv) {
                case Wave: { q = std::sin(u * M_PI); const double z = (1 - edge) * 5; if (z >= .1) q = std::tanh(q * (1 + z)) / std::tanh(1 + z); break; }
                case Steps: q = pat[((st % 8) + 8) % 8] * 2 - 1; break;
                case Loud: q = 2 * std::min(1.0, env / top * 1.15) - 1; break;
                case Hits: q = tg; break;
                default: q = chance(st) * 2 - 1;
            }
            m += (q - m) * glide;
            const double f = fil.tick(), ph = pha.tick(), pn = pan.tick(), vo = vol.tick(), fr = freq.tick(), rs = res.tick(), wm = warm.tick(), op = opps.tick();
            if ((at++ & 15) == 0) for (int k = 0; k < 2; k++) {
                const double mm = k ? m * (1 - 2 * op) : m, t = tanAt(700 * std::exp2(ph * 2.2 * mm));
                ch[k].g.to(tanAt(std::exp(fr + f * 3 * mm * sat::LN2)), first); ch[k].a.to((t - 1) / (t + 1), first); if (k) first = false;
            }
            const double kr = 1 / (.55 + rs * rs * 9), mixF = std::min(1.0, f * 8), mixP = .5 * std::min(1.0, ph * 4), lv = 1 - vo * (1 - m) * .5, z = (m * pn + 1) * M_PI / 4, gp[2] = {std::cos(z) * M_SQRT2 * lv, std::sin(z) * M_SQRT2 * lv};
            const double dr = 1 + wm * 5, back = sat::fN(0, dr * .2) > 0 ? .2 / sat::fN(0, dr * .2) : 1, wmix = std::min(1.0, wm * 20);
            for (int k = 0; k < 2; k++) {
                Side& S = ch[k]; double x = k ? x1 : x0; const double G = S.g.tick(), A = S.a.tick();
                double y = x; for (int w = 0; w < 2; w++) { double* s = S.z + w * 2; const double kk = w ? kr : 1.2, d = 1 / (1 + G * (G + kk)), v3 = y - s[1], v1 = d * s[0] + G * d * v3, v2 = s[1] + G * v1; s[0] = 2 * v1 - s[0]; s[1] = 2 * v2 - s[1]; y = v2; }
                x += (y - x) * mixF;
                if (mixP > 0) { y = x + S.fb * .55; for (double& w : S.ap) { const double v = y - A * w, o = A * v + w; w = v; y = o; } S.fb = y; x += (y - x) * mixP; }
                if (wm > 0) { double o[2]; S.u.up(x, o[0], o[1]); for (double& v : o) { const double w = v * dr, F = sat::FN(0, w), d = w - S.ax; v = S.flat.tick(d > 1e-5 || d < -1e-5 ? (F - S.aF) / d : sat::fN(0, .5 * (w + S.ax))) * back; S.ax = w; S.aF = F; } x += (S.d.down(o[0], o[1]) - x) * wmix; }
                x *= gp[k]; (k ? oR : oL)[i] = (float)x; w1 = std::max(w1, (float)std::fabs(x));
            }
            wi = std::max(wi, (float)a);
        }
        if ((cnt += n) >= 256) { r[0] = (float)m; r[1] = w1; r[2] = wi; w1 = wi = 0; cnt = 0; seq_++; }
    }
    void flushTiny() override { auto z = [](double& v) { if (std::fabs(v) < 1e-30) v = 0; }; for (auto& s : ch) { for (double& v : s.z) z(v); for (double& v : s.ap) z(v); z(s.fb); s.u.flushAll(); s.d.flushAll(); s.flat.flushAll(); } z(env); z(hf); z(hs); }
    // for the picture: where the mover is (-1 to 1), how loud it comes out, how loud it came in
    float r[3] = {0, 0, 0}, w1 = 0, wi = 0; int cnt = 0; uint32_t seq_ = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = seq_; for (int i = 0; i < 3; i++) o[i] = r[i]; return 3; }
};

}  // namespace move
}  // namespace al
