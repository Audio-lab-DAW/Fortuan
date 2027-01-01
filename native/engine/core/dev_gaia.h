// SPDX-License-Identifier: GPL-3.0-or-later
// Gaia as an effect ('gaia', 31 Dec 2026, Ilja's picks; the instrument is native/instruments/gaia.cpp): the sound that goes
// in sets the Earth ringing. A bank of resonators stands on the tone picked (core/earth.h), at its ratios and an octave
// below them; Source says which ratios:
//   Slow ringing   the free oscillations of the Earth
//   Whistlers      every hit sends the bank falling in from above
//   Schumann       the resonances under the ionosphere, breathing 7.83 times a second (in step with the song's place)
//   Bowls          the uneven partials of a singing bowl
//   Hydrogen line  one note at 338.65 Hz
// By night at the place set, the whole output loses its top (Daylight). Nothing here claims to do anything to a listener.
#pragma once
#include <array>
#include "ceremony.h"
#include "device.h"
#include "earth.h"

namespace al {
namespace gaiafx {

struct Gaia : Processor {
    static constexpr int NM = 24, CT = 32;
    struct Res { double x = 0, y = 0; };
    RenderContext& c; double sr;
    Res res[2][NM];
    double cr[NM] = {}, ci[NM] = {}, g[NM] = {}, amp[NM] = {}, lo[2][2] = {};
    int left = 0, src = earth::Ring, count = 0, look = 0;
    double mix = 0, mixT = .35, out = 1, outT = 1, fc = 20000, fcT = 20000, depth = 0, width = .5;
    double envF = 0, envS = 0, since = 1e9, fall = 1e9, a1 = 0, a2 = 0, a3 = 0;
    bool first = true; float shown[5] = {}; double utc = 12, beatNow = 0; uint32_t seqNo = 0; long say = 0; double peak = 0;

    ceremony::Ceremony cere; KeyTuning tun; std::string tunText;

    explicit Gaia(RenderContext& cx) : c(cx), sr(cx.sampleRate) { cere.prepare(sr); }
    double num(const char* k, double def, double a, double b) const { const double q = p.nnNum(k, def); return std::isfinite(q) ? std::max(a, std::min(b, q)) : def; }
    bool runsOnSilence() const override { return true; }
    double tailSleepSec() const override { return cere.set.on || cere.sounding() ? 0 : num("res", 2.5, .1, 30) + 3; }   // Ceremony sounds with nothing going in
    void ready() override { ritual(); }
    void set(const JValue& np) override { Processor::set(np); look = 0; }
    void ritual() {
        ceremony::Settings& q = cere.set;
        for (const char* k : ceremony::kTexts) q.text(k, p.orStr(k, std::strcmp(k, "sacred") ? "" : "cathedral"));
        if (!q.on) return;
        q.songRoot = (int)num("kr", -1, -1, 11);
        q.placeAmt = num("samt", 45, 0, 100) / 100; q.placeSize = num("ssize", 100, 40, 200) / 100; q.droneLev = num("dlev", 50, 0, 100) / 100; q.droneOct = num("doct", 0, -2, 2);
        q.bellLev = num("blev", 50, 0, 100) / 100; q.bellBars = num("bbars", 4, 1, 64); q.countLev = num("clev", 50, 0, 100) / 100; q.bead = num("bead", 20, 0, 100) / 100;
        q.drumLev = num("flev", 50, 0, 100) / 100; q.voices = num("voices", 0, 0, 100) / 100;
        if (const std::string t = p.orStr("tun", ""); t != tunText) { tunText = t; tun.read(t); }
    }

    void tick() {
        if (--look < 0) { look = 63; ritual(); }
        src = earth::sourceOf(p.orStr("source", "ring"));
        const double tone = earth::toneHz(p.orStr("tone", "off"));
        const double lon = num("lon", 0, -180, 180), turn = num("turn", 0, -180, 180) / 180;
        utc = !earth::fromSong(p.orStr("clock", "song")) ? num("utc", 12, 0, 24) : earth::songUtc(beatNow, num("daybars", 64, 4, 512), lon);
        const double light = earth::daylight(num("date", 80, 1, 365), utc, num("lat", 50, -90, 90), lon);
        mixT = std::max(0.0, std::min(1.0, num("mix", 35, 0, 100) / 100 + turn * num("tspace", 0, -100, 100) / 100)); outT = std::pow(10.0, num("gain", 0, -24, 12) / 20); width = num("width", 50, 0, 100) / 100;
        // more room by night: it rings longer
        const double T = num("res", 2.5, .1, 30) * (1 + 2 * num("nspace", 60, 0, 100) / 100 * (1 - light)), bright = num("bright", 60, 0, 100) / 100;
        // by night another source can take over
        const std::string by = p.orStr("nsource", "off"); const int night = by == "off" ? -1 : earth::sourceOf(by);
        depth = num("pulse", 0, 0, 100) / 100; count = 0;
        for (int l = 0; l < (night < 0 ? 1 : 2); l++) {
            const int s = l ? night : src; const double part = night < 0 ? 1 : std::sqrt(l ? 1 - light : light), m = s == earth::Whistlers ? 1 + 3 * std::exp(-fall / .25) : 1;
            // the tone the bank stands on: the one picked, the Earth day when none is; the hydrogen line is its own
            const double f0 = s == earth::Radio ? earth::kHydrogen : tone > 0 ? (tone > 300 ? tone / 2 : tone) : 194.18;
            const earth::Modes& M = earth::modes(s);
            if (s == earth::Schumann) depth = std::max(.8 * part, depth);
            for (int i = 0; i < 2 * M.n; i++, count++) {
                const int j = i % M.n; const bool low = i >= M.n;
                const double f = f0 * M.r[j] * (low ? .5 : 1) * m * m, r = std::exp(-6.9 / (T * M.d[j] * sr)), w = 6.283185307179586 * std::min(f, .45 * sr) / sr;
                cr[count] = r * std::cos(w); ci[count] = r * std::sin(w);
                // as loud at its own note whatever it rings for; a hit goes in by the root of that, so a long ring is not faint
                g[count] = 2 * std::sqrt(1 - r);
                amp[count] = f > .45 * sr ? 0 : part * M.a[j] * (j ? bright * 1.4 : 1) * (low ? .6 : 1);
            }
        }
        fcT = std::min(20000.0, std::max(60.0, earth::dayCut(num("cut", 20000, 100, 20000), num("sun", 0, 0, 100) / 100, light) * std::exp2(2.5 * turn * num("tbright", 60, -100, 100) / 100)));
    }

    void process(const float* L, const float* R, float* oL, float* oR, int n) override {
        const double bpm = double(c.bpm) > 1 ? double(c.bpm) : 120, at = double(c.beat0) * 60 / bpm + (winStart + winOff) / sr;
        const double aF = 1 - std::exp(-1 / (.002 * sr)), aS = 1 - std::exp(-1 / (.06 * sr)), k = 1 - std::exp(-1 / (.01 * sr));
        for (int i = 0; i < n; i++) {
            const double l = L[i], r = R[i], lv = std::max(std::fabs(l), std::fabs(r));
            envF += (lv - envF) * aF; envS += (lv - envS) * aS; since += 1 / sr; fall += 1 / sr;
            if (envF > 2.2 * envS + .01 && since > .12) { since = 0; fall = 0; left = 0; }   // a hit
            if (left-- <= 0) {
                beatNow = double(c.beat0) * 1 + (winStart + winOff + i) * bpm / 60 / sr;
                tick(); left = CT - 1;
                if (first) { mix = mixT; out = outT; fc = fcT; first = false; }
                fc += (fcT - fc) * (1 - std::exp(-CT / (.03 * sr)));
                const double gg = std::tan(3.14159265358979 * std::min(fc, .45 * sr) / sr); a1 = 1 / (1 + gg * (gg + 1.4142136)); a2 = gg * a1; a3 = gg * a2;
            }
            mix += (mixT - mix) * k;
            double wl = 0, wr = 0;
            for (int q = 0; q < count; q++) {
                const double side = (q & 1 ? 1 : -1) * width * .8;
                Res& a = res[0][q]; Res& b = res[1][q];
                double x = a.x * cr[q] - a.y * ci[q] + l * g[q], y = a.x * ci[q] + a.y * cr[q]; a.x = x; a.y = y;
                x = b.x * cr[q] - b.y * ci[q] + r * g[q]; y = b.x * ci[q] + b.y * cr[q]; b.x = x; b.y = y;
                wl += a.x * amp[q] * (1 - side); wr += b.x * amp[q] * (1 + side);
            }
            if (depth > 0) { const double am = 1 - depth * (.5 - .5 * std::cos(6.283185307179586 * earth::kSchumann * (at + i / sr))); wl *= am; wr *= am; }
            double o[2] = {l + (wl * .5 - l) * mix, r + (wr * .5 - r) * mix};
            for (int s = 0; s < 2; s++) {
                const double v3 = o[s] - lo[s][1], v1 = a1 * lo[s][0] + a2 * v3, v2 = lo[s][1] + a2 * lo[s][0] + a3 * v3; lo[s][0] = 2 * v1 - lo[s][0]; lo[s][1] = 2 * v2 - lo[s][1];
                const double open = std::max(0.0, std::min(1.0, (fc - 15000) / 4000));   // all the way up: no filter
                o[s] = v2 + (o[s] - v2) * open;
            }
            oL[i] = (float)o[0]; oR[i] = (float)o[1];
            peak = std::max(peak * .9997, std::max(std::fabs(wl), std::fabs(wr)) * .5);
        }
        // Ceremony, then the Volume over both
        const double bpf = bpm / 60 / sr, beat = double(c.beat0) + (winStart + winOff) * bpf;
        if (cere.set.on || cere.sounding()) cere.process(oL, oR, n, beat, bpf, RenderContext::rolling(), tun);
        for (int i = 0; i < n; i++) { out += (outT - out) * k; oL[i] = (float)(oL[i] * out); oR[i] = (float)(oR[i] * out); }
        if ((say -= n) <= 0) { say = (long)(sr / 25); shown[0] = (float)std::min(1.0, peak); shown[1] = (float)fc; shown[2] = (float)utc;
            const ceremony::Round q = cere.set.on && RenderContext::rolling() ? ceremony::roundAt(beat, cere.set.count, cere.set.unit) : ceremony::Round{0, 0}; shown[3] = (float)q.at; shown[4] = (float)q.done; seqNo++; }
    }
    int drRead(float* o, uint32_t& seq) const override { if (!seqNo) return 0; seq = seqNo; std::memcpy(o, shown, sizeof shown); return 5; }
    void flushTiny() override { z(envF); z(envS); z(peak); for (auto& a : res) for (Res& q : a) { z(q.x); z(q.y); } for (auto& a : lo) for (double& q : a) z(q); }
};

}  // namespace gaiafx
}  // namespace al
