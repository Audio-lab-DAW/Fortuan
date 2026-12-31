// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The spectral effects in the native engine: Resonance Suppressor ('reson'), Pitch Shifter ('pshift') and Pitch Correction
// ('pcorr'), on one short-time Fourier transform base.
//
// The base: a window of 43 ms (N = 2048 at 48 kHz, twice that at 96), 4x overlap, Hann window in and out, overlap-add
// scaled by 1/1.5. Left and right go through one complex transform together. The output is N frames late, dry and wet
// alike; lookAhead() tells the graph.
//   Resonance Suppressor: each bin's level against a smoothed spectrum (a centred moving average over +-3 x Sharpness
//     bins); what pokes out by more than 0.35/Selectivity octaves of level is pulled down by 2^(-excess x Depth x 2.2)
//     (Soft mode x 0.6), never more than Max reduction, only between Low and High limit; each bin's gain moves at Attack
//     going down and Release coming back.
//   Pitch Shifter: a phase vocoder that moves whole peaks (Laroche and Dolson, 1999): the spectrum is cut in the dips
//     between its peaks and each piece goes to its new place in one, turned by one angle, so the bins of a partial keep
//     their phases to each other and left keeps its phase to right; bins of a second partial close by turn on their own. A peak where there was none before starts unturned:
//     a hit stays a hit. Preserve formants: the spectrum's envelope (a moving average over about 1.3 kHz) is divided out
//     and put back at the new place, shifted by Formant semitones. The ratio glides in the log domain (8 ms). A shift of
//     nothing is the input itself.
//   Pitch Correction: the same shifter with a YIN pitch detector (75 Hz to 1 kHz, threshold 0.15, parabolic) on the
//     mono sum; the nearest note of the scale (Key and Scale, or the custom notes) plus Tuning offset is the target,
//     reached at Retune speed (1 ms = at once), by Correction amount. No pitch found: back to no shift at that speed.
// Every knob takes effect at the next hop and is crossfaded by the four overlapping windows (about 10 ms a step);
// Mix glides per sample (8 ms). Automation and bypass come through the chain as for every device; offline renders run
// the same code, so a bounce equals playback.
#pragma once
#include <cmath>
#include <cstring>
#include <vector>
#include "../../dsp/al_dsp.h"
#include "../../dsp/al_fft.h"
#include "device.h"

namespace al {
namespace stft {

using namespace al::dsp;


struct Stft : Processor {
    static constexpr int OS = 4;
    const double sr;
    const int up, N, H, NH;   // up: 1 to 50 kHz, 2 at 88 and 96, 4 at 176 and 192: the window lasts as long at every rate
    ComplexFft<double> fft;
    std::vector<double> win, inb[2], outb[2], re[2], im[2];   // re, im: the bins 0 to N / 2 of left and right
    int wp = 0, cnt = 0;
    Smoother mixS;
    bool first = true, dirty = true;
    explicit Stft(RenderContext& c) : sr(c.sampleRate), up(sr > 128000 ? 4 : sr > 64000 ? 2 : 1), N(2048 * up), H(N / OS), NH(N / 2 + 1) {
        fft.init(N); win.resize(N);
        for (int i = 0; i < N; i++) win[i] = .5 - .5 * std::cos(kTau * i / N);
        for (int c2 = 0; c2 < 2; c2++) { inb[c2].assign(N, 0); outb[c2].assign(N, 0); re[c2].assign(N, 0); im[c2].assign(N, 0); }
        mixS.setTime(8, sr);
    }
    int lookAhead() const override { return N; }
    void set(const JValue& np) override { Processor::set(np); dirty = true; }
    virtual void params() {}          // read the knobs (at most once per hop)
    virtual void hop() {}             // once per hop, before the two channels
    virtual void spectra() = 0;       // change re and im of both channels (bins 0 to N / 2)
    virtual void sample(double, double) {}
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        if (dirty || first) {
            const double m = clampd(p.nnNum("mix", 100), 0, 100) / 100;
            if (first) mixS.snap(m); else mixS.set(m);
            params(); first = false; dirty = false;
        }
        const double g = 1.0 / (OS * .375);
        for (int i = 0; i < n; i++) {
            const double in[2] = {L[i], R ? R[i] : L[i]}, m = mixS.tick();
            sample(in[0], in[1]);
            for (int c = 0; c < 2; c++) {
                const double dry = inb[c][wp];
                inb[c][wp] = in[c];
                (c ? oR : oL)[i] = (float)(dry * (1 - m) + outb[c][wp] * g * m);
                outb[c][wp] = 0;
            }
            wp = (wp + 1) & (N - 1);
            if (++cnt >= H) { cnt = 0; frames(); }
        }
    }
    // the spectra of two windowed channels from one complex transform: l + i r goes in, the even and the odd part come out
    void both(const std::vector<double>* ib, std::vector<double>* x, std::vector<double>* y) {
        double* a = x[0].data(); double* b = y[0].data(); double* c = x[1].data(); double* d = y[1].data();
        for (int i = 0; i < N; i++) { const int j = (wp + i) & (N - 1); a[i] = ib[0][j] * win[i]; b[i] = ib[1][j] * win[i]; }
        fft.run(a, b, false);
        c[0] = b[0]; c[N / 2] = b[N / 2]; b[0] = b[N / 2] = d[0] = d[N / 2] = 0;
        for (int k = 1; k < N / 2; k++) {
            const double p = a[k], q = b[k], u = a[N - k], v = b[N - k];
            a[k] = .5 * (p + u); b[k] = .5 * (q - v); c[k] = .5 * (q + v); d[k] = .5 * (u - p);
        }
    }
    void frames() {
        hop();
        both(inb, re, im);
        spectra();
        double* a = re[0].data(); double* b = im[0].data(); const double* c = re[1].data(); const double* d = im[1].data();
        b[0] = c[0]; b[N / 2] = c[N / 2];
        for (int k = 1; k < N / 2; k++) {
            const double p = a[k], q = b[k], u = c[k], v = d[k];
            a[k] = p - v; b[k] = q + u; a[N - k] = p + v; b[N - k] = u - q;
        }
        fft.run(a, b, true);
        double* l = outb[0].data(); double* r = outb[1].data();
        for (int i = 0; i < N; i++) { const int j = (wp + i) & (N - 1); l[j] += a[i] * win[i]; r[j] += b[i] * win[i]; }
    }
    void flushTiny() override {}
};

// ---------- Resonance Suppressor ----------
// task ASG2 (14 Dec): a key input (lane K's sidechain row, f.p.sc, as the web's al-asgreson). With a key, a bin is pulled down
// where the KEY pokes out of this sound's smoothed spectrum (key level / smoothed input level, the same threshold and
// curve), so the sound makes room exactly at the key's partials (soothe2's sidechain style). The key is buffered and
// windowed like the input, so both stay aligned. No key: the code path and every number are as before.
struct Reson : Stft {
    std::vector<double> gr[2], mag, sm, pre;
    std::vector<double> kin[2], kre[2], kim[2], kmag;   // task ASG2
    const float* kL = nullptr; const float* kR = nullptr; int ki = 0; bool kOn = false;
    double depth = .5, sel = 1, lo = 80, hi = 12000, att = .5, rel = .1, floorG = .125, soft = 1, grAvg = 0, grMax = 0, grA0 = 0, grM0 = 0;
    int w = 24;
    explicit Reson(RenderContext& c) : Stft(c) {
        for (auto& g : gr) g.assign(NH, 1.0);
        mag.assign(NH, 0); sm.assign(NH, 0); pre.assign(NH + 1, 0);
        for (int c2 = 0; c2 < 2; c2++) { kin[c2].assign(N, 0); kre[c2].assign(N, 0); kim[c2].assign(N, 0); }
        kmag.assign(NH, 0);
    }
    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        kL = keyL ? keyL + keyPos : nullptr; kR = keyR ? keyR + keyPos : kL; ki = 0; kOn = kL != nullptr;
        Stft::process(L, R, oL, oR, n);
    }
    void sample(double, double) override { if (kL) { kin[0][wp] = kL[ki]; kin[1][wp] = kR[ki]; ki++; } }
    void params() override {
        depth = clampd(p.nnNum("depth", 50), 0, 100) / 100;
        sel = std::max(.2, p.nnNum("sel", 1));
        const double shp = clampd(p.nnNum("sharp", 8), 1, 40);
        w = std::max(2, (int)std::lround(shp * 3));
        lo = clampd(p.orNum("lo", 80), 10, 22000); hi = clampd(p.orNum("hi", 12000), 10, 24000);
        const double hs = (double)H / sr;
        att = 1 - std::exp(-hs / std::max(.001, clampd(p.orNum("att", 10), .1, 1000) / 1000));
        rel = 1 - std::exp(-hs / std::max(.001, clampd(p.orNum("rel", 120), 1, 5000) / 1000));
        floorG = dbToGain(-clampd(p.nnNum("max", 18), 0, 60));
        soft = p.is("mode", "soft") ? .6 : 1;
    }
    void spectra() override {
        if (kOn) both(kin, kre, kim);   // the key's spectra, same window and frame
        for (int c = 0; c < 2; c++) channel(c, re[c].data(), im[c].data());
    }
    void channel(int c, double* re, double* im) {
        const double fpb = sr / N;
        for (int k = 0; k < NH; k++) mag[k] = std::sqrt(re[k] * re[k] + im[k] * im[k]);
        if (kOn) for (int k = 0; k < NH; k++) kmag[k] = std::sqrt(kre[c][k] * kre[c][k] + kim[c][k] * kim[c][k]);
        const double* dm = kOn ? kmag.data() : mag.data();
        pre[0] = 0; for (int k = 0; k < NH; k++) pre[k + 1] = pre[k] + mag[k];
        for (int k = 0; k < NH; k++) { const int a = std::max(0, k - w), b = std::min(NH - 1, k + w); sm[k] = (pre[b + 1] - pre[a]) / (b - a + 1) + 1e-9; }
        std::vector<double>& g = gr[c];
        const double th = .35 / sel, amt = depth * 2.2 * soft;
        double sum = 0, mx = 1; int nb = 0;
        for (int k = 1; k < NH - 1; k++) {
            const double f = k * fpb;
            double t = 1;
            if (f >= lo && f <= hi) {
                const double over = std::max(0.0, std::log2(dm[k] / sm[k] + 1e-30) - th);
                if (over > 0) t = std::exp2(-over * amt);
            }
            const double tg = std::max(floorG, t), g0 = g[k];
            g[k] = g0 + (tg - g0) * (tg < g0 ? att : rel);
            re[k] *= g[k]; im[k] *= g[k];
            if (f >= lo && f <= hi) { sum += g[k]; nb++; mx = std::min(mx, g[k]); }
        }
        // task NB (GEM note, 9 Dec): both channels are read; the meters show the channel with more reduction, so a
        // right-panned sound no longer reads as flat (the left channel is held until the right one of the same hop).
        const double av = gainToDb(nb ? sum / nb : 1), mxd = gainToDb(mx);
        if (c == 0) { grA0 = av; grM0 = mxd; }
        else { grAvg = std::min(grA0, av); grMax = std::min(grM0, mxd); drSeq++; }
    }
    std::vector<std::pair<std::string, double>> meters() const override { return {{"grAvgDb", grAvg}, {"grMaxDb", grMax}}; }
    // the display report (the Mixer's live sign), one per hop: the dB it takes off the part it turns down the most, and on average
    uint32_t drSeq = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = drSeq; o[0] = (float)grMax; o[1] = (float)grAvg; return 2; }
};

// ---------- Pitch Shifter (and, with auto, Pitch Correction) ----------
struct PShift : Stft {
    const bool autoTune;
    std::vector<double> lre[2], lim[2], ore[2], oim[2], pw, lpw, tr, ti, ur, ui, env, pre;   // the frame before, the frame that goes out, power now and before, each bin's turn before and now
    std::vector<int> pk;
    double lr = 0, lrT = 0, rr = 1, fShift = 1, f0 = 0, tg = 0, rShow = 1, r = 1;
    bool keep = true, mask[12];
    double speed = 20, amount = 1, tune = 0;
    // YIN: the last 2048 mono samples, at 44 to 48 kHz whatever the song's rate is (the mean of `up` of them)
    static constexpr int YN = 2048;
    ComplexFft<double> yfft; double ys = 0; int yc = 0;
    std::vector<float> dc, yd;
    std::vector<double> yr, yi, zr, zi, pre2;
    int dw = 0;
    PShift(RenderContext& c, bool a) : Stft(c), autoTune(a) {
        for (int i = 0; i < 2; i++) { lre[i].assign(NH, 0); lim[i].assign(NH, 0); ore[i].assign(NH, 0); oim[i].assign(NH, 0); }
        for (auto* v : {&pw, &lpw, &ti, &ui}) v->assign(NH, 0);
        tr.assign(NH, 1); ur.assign(NH, 1); env.assign(NH, 1); pre.assign(NH + 1, 0); pk.reserve(NH);
        yfft.init(YN); dc.assign(YN, 0); yd.assign(YN / 2 + 2, 0);
        yr.assign(YN, 0); yi.assign(YN, 0); zr.assign(YN, 0); zi.assign(YN, 0); pre2.assign(YN + 1, 0);
        for (bool& m : mask) m = true;
    }
    void params() override {
        if (!autoTune) {
            lrT = clampd(p.orNum("pitch", 0), -48, 48) / 12 + clampd(p.orNum("fine", 0), -100, 100) / 1200;
            fShift = std::exp2(clampd(p.orNum("formant", 0), -24, 24) / 12);
        } else {
            lrT = 0; fShift = 1;
            speed = clampd(p.nnNum("speed", 20), 0, 1000); amount = clampd(p.nnNum("amount", 100), 0, 100) / 100; tune = clampd(p.orNum("tune", 0), -100, 100);
            // the scale: the custom notes, else the named scale moved to the key (the page's pcMask)
            const JValue& mk = p.at("mask");
            bool any = false;
            if (p.truthy("cus") && mk.t == JValue::Array && mk.a.size() >= 12) {
                for (int i = 0; i < 12; i++) { const JValue& v = mk.a[i]; mask[i] = v.t == JValue::Bool ? v.b : (v.t == JValue::Number && v.n != 0); any |= mask[i]; }
            } else {
                static const struct { const char* n; int s[12]; int k; } SC[] = {
                    {"chrom", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, 12}, {"major", {0, 2, 4, 5, 7, 9, 11}, 7}, {"minor", {0, 2, 3, 5, 7, 8, 10}, 7},
                    {"pentmaj", {0, 2, 4, 7, 9}, 5}, {"pentmin", {0, 3, 5, 7, 10}, 5}, {"harm", {0, 2, 3, 5, 7, 8, 11}, 7},
                    {"dorian", {0, 2, 3, 5, 7, 9, 10}, 7}, {"blues", {0, 3, 5, 6, 7, 10}, 6}};
                const std::string sn = p.orStr("scaleN", "chrom");
                int si = 0; for (int i = 0; i < 8; i++) if (sn == SC[i].n) si = i;
                const int key = ((int)p.orNum("key", 0) % 12 + 12) % 12;
                for (bool& m : mask) m = false;
                for (int j = 0; j < SC[si].k; j++) mask[(SC[si].s[j] + key) % 12] = true;
                any = true;
            }
            if (!any) for (bool& m : mask) m = true;
        }
        keep = p.notFalse("keep");
        if (first) lr = lrT;
    }
    void sample(double l, double r2) override { ys += (l + r2) * .5; if (++yc < up) return; dc[dw] = (float)(ys / up); ys = 0; yc = 0; dw = (dw + 1) & (YN - 1); }
    // YIN's difference function from one correlation by FFT (d(t) = e(a) + e(b_t) - 2 r(t)): 3 FFTs a hop instead of
    // the web's 640 x 760 products (6 % of a core per instance in the first version)
    double yin() {
        const double yr0 = sr / up; const int W = 1400, maxL = std::min((int)(yr0 / 70), 640), minL = (int)(yr0 / 1000);
        if (maxL >= W) return 0;
        const int J = W - maxL;
        double* xr = yr.data(); double* xi = yi.data(); double* ar = zr.data(); double* ai = zi.data();
        for (int i = 0; i < YN; i++) { const double v = i < W ? (double)dc[(dw + i) & (YN - 1)] : 0.0; xr[i] = v; xi[i] = 0; ar[i] = i < J ? v : 0.0; ai[i] = 0; }
        double ea = 0; for (int j = 0; j < J; j++) ea += ar[j] * ar[j];
        if (ea < 1e-8 * J) return 0;   // task NB 1.35: silence (under -80 dBFS rms) has no pitch (it read 1000 Hz)
        std::vector<double>& pb = pre2; pb[0] = 0; for (int i = 0; i < W; i++) pb[i + 1] = pb[i] + xr[i] * xr[i];
        yfft.run(xr, xi, false); yfft.run(ar, ai, false);
        for (int k = 0; k < YN; k++) { const double r2 = ar[k] * xr[k] + ai[k] * xi[k], i2 = ar[k] * xi[k] - ai[k] * xr[k]; xr[k] = r2; xi[k] = i2; }
        yfft.run(xr, xi, true);   // xr[t] = sum a[j] x[j + t]
        double run = 0;
        for (int t = 1; t <= maxL; t++) {
            const double s = std::max(0.0, ea + (pb[t + J] - pb[t]) - 2 * xr[t]);
            run += s;
            yd[t] = (float)(s * t / std::max(1e-12, run));
        }
        int best = -1;
        for (int t = minL; t < maxL; t++) if (yd[t] < .15f) { while (t + 1 < maxL && yd[t + 1] < yd[t]) t++; best = t; break; }
        if (best < 1) return 0;
        const double a = yd[best - 1], b = yd[best], c = yd[best + 1], den = a - 2 * b + c, sh = den != 0 ? .5 * (a - c) / den : 0;
        return yr0 / (best + sh);
    }
    void hop() override {
        const double hs = (double)H / sr;
        lr += (lrT - lr) * (1 - std::exp(-hs / .008));
        if (std::fabs(lr - lrT) < 1e-7) lr = lrT;
        r = std::exp2(lr);
        if (autoTune) {
            double raw = 1;
            f0 = yin();
            if (f0 > 0) {
                const double midi = 69 + 12 * std::log2(f0 / 440);
                double best = midi, bd = 99;
                const int base = (int)std::lround(midi);
                for (int m = base - 7; m <= base + 7; m++) if (mask[((m % 12) + 12) % 12]) { const double d = std::fabs(m - midi); if (d < bd) { bd = d; best = m; } }
                tg = best + tune / 100;
                raw = std::pow(std::exp2((tg - midi) / 12), amount);
            } else tg = 0;
            const double a = speed <= 1 ? 1 : 1 - std::exp(-hs * 1000 / speed);
            rr += (raw - rr) * a;
            r *= rr;
        } else if (hc % 3 == 2) {   // task NB 1.35: the Pitch Shifter's keyboard shows the detected note (display only)
            f0 = yin(); tg = f0 > 0 ? 69 + 12 * std::log2(f0 / 440) + 12 * lr : 0;
        }
        rShow = r;
        if (++hc % 3 == 0) drSeq++;   // task NB 1.35: one report every 3 hops, as the web worklet posts
    }
    // Peaks and turns are found once for left and right together. A peak is a bin louder than its neighbours; the piece round it
    // reaches to the quietest bin on the way to the next. How far the peak's phase went since the last hop tells its true
    // frequency, and that how far it has to move: by whole bins (the 4x overlap leaves the rest 50 dB down) and by a turn
    // that grows by what the move adds per hop. The turn is about the middle of the window, so a move by an odd number of
    // bins changes the sign.
    void spectra() override {
        double* const a = re[0].data(); double* const b = im[0].data(); double* const c = re[1].data(); double* const d = im[1].data();
        const double ex = kTau * H / N, shift = r - 1; const bool form = keep && (shift != 0 || fShift != 1), still = shift == 0;
        for (int k = 0; k < NH; k++) pw[k] = a[k] * a[k] + b[k] * b[k] + c[k] * c[k] + d[k] * d[k];
        pk.clear();
        for (int k = 1; k < NH - 1; k++) {
            const double v = pw[k];
            if (v > 1e-16 && v > pw[k - 1] && v >= pw[k + 1]) pk.push_back(k);
        }
        if (form) envelope();
        for (int i = 0; i < 2; i++) { std::fill(ore[i].begin(), ore[i].end(), 0.0); std::fill(oim[i].begin(), oim[i].end(), 0.0); }
        int from = 0;
        for (size_t n = 0; n < pk.size(); n++) {
            const int k = pk[n]; int to = NH;
            if (n + 1 < pk.size()) { to = k + 1; for (int j = k + 2; j <= pk[n + 1]; j++) if (pw[j] < pw[to]) to = j; }
            // how far bin j has to go: its phase since the last hop tells its true frequency
            auto way = [&](int j) {
                const double x = a[j] * lre[0][j] + b[j] * lim[0][j] + c[j] * lre[1][j] + d[j] * lim[1][j];
                const double y = b[j] * lre[0][j] - a[j] * lim[0][j] + d[j] * lre[1][j] - c[j] * lim[1][j];
                double t = std::atan2(y, x) - j * ex; t -= kTau * std::nearbyint(t / kTau);
                return (j + OS * t / kTau) * shift;
            };
            const double at = still ? 0 : way(k); const int move = (int)std::lround(at);
            const bool fresh = pw[k] >= 8 * std::max(lpw[k], std::max(lpw[k - 1], lpw[k + 1]));
            const double sg = move & 1 ? -1 : 1, floor = pw[k] * 1e-4;
            const double cw = std::cos(at * ex), sw = std::sin(at * ex);
            for (int j = from; j < to; j++) {
                double cr = 1, ci = 0;
                if (still) { cr = tr[j]; ci = ti[j] * .7; const double q = 1 / std::sqrt(cr * cr + ci * ci + 1e-30); cr *= q; ci *= q; }   // nothing to move: an old turn unwinds
                else if (!fresh) {
                    // a bin that goes the peak's way turns with the peak; one that belongs to another partial close by turns its own
                    double u = cw, v = sw; int h = k;
                    if (j != k && pw[j] > floor) { const double w = way(j); if (std::fabs(w - at) > .15 * std::fabs(shift)) { u = std::cos(w * ex); v = std::sin(w * ex); h = j; } }
                    cr = tr[h] * u - ti[h] * v; ci = tr[h] * v + ti[h] * u;
                }
                ur[j] = cr; ui[j] = ci;
                const int o = j + move; if (o < 0 || o >= NH) continue;
                const double g = (form ? envAt(o) / env[j] : 1) * sg, gr = cr * g, gi = ci * g;
                ore[0][o] += a[j] * gr - b[j] * gi; oim[0][o] += a[j] * gi + b[j] * gr;
                ore[1][o] += c[j] * gr - d[j] * gi; oim[1][o] += c[j] * gi + d[j] * gr;
            }
            from = to;
        }
        if (pk.empty()) { std::fill(ur.begin(), ur.end(), 1.0); std::fill(ui.begin(), ui.end(), 0.0); }
        std::swap(tr, ur); std::swap(ti, ui); std::swap(pw, lpw);
        for (int i = 0; i < 2; i++) for (int k = 0; k < NH; k++) { lre[i][k] = re[i][k]; lim[i][k] = im[i][k]; re[i][k] = ore[i][k]; im[i][k] = oim[i][k]; }
        for (int i = 0; i < 2; i++) im[i][0] = im[i][NH - 1] = 0;
    }
    void envelope() {   // a moving average of both channels' levels over 2 wd + 1 bins
        const int wd = std::max(2, N / 72 / up);
        pre[0] = 0; for (int k = 0; k < NH; k++) pre[k + 1] = pre[k] + std::sqrt(pw[k]);
        for (int k = 0; k < NH; k++) { const int a = std::max(0, k - wd), b = std::min(NH - 1, k + wd); env[k] = (pre[b + 1] - pre[a]) / (b - a + 1) + 1e-9; }
    }
    double envAt(int j) const { const double q = j / fShift; const int i = (int)q; return i + 1 < NH ? env[i] + (env[i + 1] - env[i]) * (q - i) : env[NH - 1]; }
    std::vector<std::pair<std::string, double>> meters() const override { return {{"f0", f0}, {"tg", tg}, {"r", rShow}}; }
    // task NB 1.35 (task GEM's notes): the display report ("dr" in the meter line): f0 in Hz (0 = no pitch), tg the target
    // note (MIDI, cents as fractions; the Pitch Shifter: the shifted note) and r the ratio, for the keyboard and the pitch lines
    uint32_t drSeq = 0; int hc = 0;
    int drRead(float* o, uint32_t& seq) const override { seq = drSeq; o[0] = (float)f0; o[1] = (float)tg; o[2] = (float)rShow; return 3; }
};

struct PitchShifter : PShift { explicit PitchShifter(RenderContext& c) : PShift(c, false) {} };
struct PitchCorrect : PShift { explicit PitchCorrect(RenderContext& c) : PShift(c, true) {} };

}  // namespace stft
}  // namespace al
