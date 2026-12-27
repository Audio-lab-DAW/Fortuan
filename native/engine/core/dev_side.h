// The Sidechain ('side'): a pump locked to the song's beats, with a Punch and a Sustain (two compressors beside the sound).
//   out = (in x dry + punch compressor x its level + sustain compressor x its level) x duck
//   duck = 1 - Depth x (1 - phase / Shape)^2 over the first part of every step of `sync`, 1 after it
//   Punch below 0 and Sustain below 0 turn the dry sound down instead
// The phase is the song's place, so the first beat ducks like every other one, also after a change of tempo. (Until 27 Dec 2026
// an oscillator made it, as in the web app: it began at the second beat, and until then the sound was up to 4 dB too loud.)
// The compressors are Chromium's (dyncomp.h) without its 6 ms wait: beside the direct sound that wait made a comb filter.
#pragma once
#include <string>
#include "../../dsp/al_dsp.h"
#include "device.h"
#include "dyncomp.h"

namespace al {
namespace side {

struct Side : Processor {
    static constexpr int kMaxPiece = 512;
    // one compressor beside the sound. It runs only while it is heard; switched on it listens for 40 ms before it comes in, so
    // its front does not jump out uncompressed
    struct Beside {
        cr::DynamicsCompressor c; dsp::Smoother g; int warm = 0; const int wait; float l[kMaxPiece], r[kMaxPiece];
        Beside(double sr, double at, double rl, double ratio, double th) : c((float)sr), wait((int)(.04 * sr)) {
            c.setAttack(at); c.setRelease(rl); c.setRatio(ratio); c.setThreshold(th); c.setPreDelay(0); g.setTime(10, sr);
        }
        bool run(const float* L, const float* R, int n, double to, bool first) {
            if (first) { g.snap(to); warm = wait; }
            if (to <= 0 && g.v <= 0) { if (warm) { c.Reset(); warm = 0; } return false; }
            c.process(L, R, l, r, (unsigned)n);
            g.set(warm >= wait ? to : 0); warm = std::min(wait, warm + n);
            return true;
        }
    };
    RenderContext& c; const double sr; Beside punch, sus; dsp::Smoother dry, dep, shp; double duck = 1, fall = 0; bool first = true;
    explicit Side(RenderContext& cx) : c(cx), sr(cx.sampleRate), punch(sr, .03, .12, 20, -40), sus(sr, .001, .25, 12, -36) {
        for (dsp::Smoother* s : {&dry, &dep, &shp}) s->setTime(12, sr);
        fall = dsp::tauCoef(.0003, sr);
    }
    static double syncBeats(const std::string& s) {
        static const struct { const char* k; double v; } T[] = {{"1/2", 2}, {"1/4 dotted", 1.5}, {"1/4 triplet", 2.0 / 3}, {"1/8", .5}, {"1/8 dotted", .75}, {"1/8 triplet", 1.0 / 3}, {"1/16", .25}};
        for (auto& t : T) if (s == t.k) return t.v;
        return 1;
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        for (int i = 0; i < n; i += kMaxPiece) piece(L + i, R + i, oL + i, oR + i, std::min(kMaxPiece, n - i), i);
    }
    void piece(const float* L, const float* R, float* oL, float* oR, int n, int at) {
        const double pu = dsp::clampd(p.nnNum("punch", 0), -100, 100) / 100, su = dsp::clampd(p.nnNum("sustain", 0), -100, 100) / 100;
        dry.set(std::max(0.0, 1 + std::min(0.0, pu) * .6 + std::min(0.0, su) * .5));
        dep.set(dsp::clampd(p.nnNum("depth", 80), 0, 100) / 100); shp.set(dsp::clampd(p.nnNum("shape", 45), 5, 100) / 100);
        const bool P = punch.run(L, R, n, std::max(0.0, pu) * 2.2, first), S = sus.run(L, R, n, std::max(0.0, su) * 3, first);
        const double len = syncBeats(p.at("sync").t == JValue::String ? p.at("sync").s : std::string()), bps = std::max(20.0, double(c.bpm)) / 60 / sr;
        double ph = (double(c.beat0) + (winStart + winOff + at) * bps) / len + 1e-9; ph -= std::floor(ph); const double inc = bps / len;
        if (first) for (dsp::Smoother* s : {&dry, &dep, &shp}) s->snap(s->target);
        for (int i = 0; i < n; i++) {
            const double sh = shp.tick(), d = dep.tick(), u = ph < sh ? 1 - ph / sh : 0, to = 1 - d * u * u;
            ph += inc; if (ph >= 1) ph -= 1;
            duck = to >= duck || (first && !i) ? to : to + (duck - to) * fall;   // down within a millisecond, not in one step: no click
            double l = L[i], r = R[i], out = duck, more = 0; const double k = dry.tick(); l *= k; r *= k;
            if (P) { const double g = punch.g.tick(); more += g; l += punch.l[i] * g; r += punch.r[i] * g; }
            if (S) { const double g = sus.g.tick(); more += g; l += sus.l[i] * g; r += sus.r[i] * g; }
            if (P || S) out *= 1 - .3 * std::min(1.0, more * 5);   // the compressors add up with the sound now: as loud as with the old wait
            oL[i] = (float)(l * out); oR[i] = (float)(r * out);
            if (duck < drWin) drWin = duck;
        }
        first = false;
        if ((drCnt += n) >= 512) { drCnt = 0; drLow = drWin; drWin = 1; drSeq++; }
    }
    // the display report (the Mixer's live sign): the lowest gain of the pump over the last 512 frames
    double drWin = 1, drLow = 1; int drCnt = 0; uint32_t drSeq = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = drSeq; o[0] = (float)drLow; return 1; }
    void flushTiny() override {}
    std::vector<std::pair<std::string, double>> meters() const override { return {{"gain", duck}}; }
};

}  // namespace side
}  // namespace al
