// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// A warped clip's stretching, the one way for all: the arrangement's renders (ajob.h, kind "stretch"), a clip with devices or a pitch
// (app/clipfx/pitch.cpp), the Pitch tool, Remove silence and the Spectrum window.
//   kind: "" or "smooth" (Smooth), "ton" (Tones), "tex" (Texture), "beats", "pitch" / "repitch" / "re-pitch" (Re-Pitch), "cx" (Complex),
//         "auto" (Beats where the sound is drums, else Complex)
// A clip has one kind, and every piece between two markers can have its own (How::kinds). Where Complex would stretch nothing, the
// recording itself is heard. A pitch line (How::line) is sung in the same pass as Complex, after the stretching for the other kinds.
#pragma once
#include <map>
#include <string>
#include "aj_cx.h"
#include "aj_listen.h"
#include "aj_warp.h"

namespace al {
namespace aj {

struct How {
    std::string mode, q;                                // the clip's kind; Complex: "" Normal, "l" Light, "h" High
    std::vector<std::pair<double, std::string>> kinds;  // from this second of the recording on: this kind ("" = the clip's), rising
    std::string gap;                                    // Beats, what fills a gap: "" the tail loops, "b" back and forth, "o" silence
    double env = 100;                                   // Beats, how long a hit rings, 0..100
    double grain = 60, flux = .25;                      // Texture: milliseconds, 0..1
    double tones = 1;                                   // Tones: grain, x the sound's own
    double tight = 0;                                   // every kind: 0..1, the sound between two hits dies away
    std::vector<double> add, cut;                       // hits set and taken away by hand, seconds of the recording
    std::vector<Pt> line;                               // the pitch line: t = seconds of the output, s = semitones
    double formant = 0;                                 // semitones, with a pitch
};

inline bool sameKind(const std::string& a, const std::string& b) {
    auto plain = [](const std::string& k) { return k == "smooth" ? std::string() : k == "repitch" || k == "re-pitch" ? std::string("pitch") : k; };
    return plain(a) == plain(b);
}

// the hits of a recording with the ones that were changed by hand
inline std::vector<double> hitsOf(const std::vector<const float*>& chs, size_t N, double sr, const How& h) {
    std::vector<double> on = onsets(chs[0], chs.size() > 1 ? chs[1] : chs[0], N, sr);
    if (h.add.empty() && h.cut.empty()) return on;
    on.erase(std::remove_if(on.begin(), on.end(), [&](double x) { for (double c : h.cut) if (std::fabs(c - x) < .03) return true; return false; }), on.end());
    for (double a : h.add) if (std::none_of(on.begin(), on.end(), [&](double x) { return std::fabs(x - a) < .012; })) on.push_back(a);
    std::sort(on.begin(), on.end());
    return on;
}

// what Auto takes around a second of the recording: six seconds are listened to, so a single hit does not decide
inline std::string autoKind(const std::vector<const float*>& chs, size_t N, double sr, const std::vector<double>& on, double at) {
    const double len = (double)N / sr, a = std::max(0.0, std::min(at - 3, len - 6)), z = std::min(len, a + 6);
    const size_t i0 = (size_t)(a * sr), n = std::min(N, (size_t)(z * sr)) - i0;
    std::vector<double> in; for (double x : on) if (x >= a && x < z - .05) in.push_back(x - (double)i0 / sr);
    return in.size() >= 4 && drum(chs[0] + i0, (chs.size() > 1 ? chs[1] : chs[0]) + i0, n, sr, in) >= 6 ? "beats" : "cx";
}

// the kind of every piece, Auto worked out
inline std::vector<std::string> kindsOf(const std::vector<const float*>& chs, size_t N, double sr, const std::vector<Pt>& pts, const How& h, const std::vector<double>& on) {
    std::vector<std::string> k; std::map<long, std::string> heard;
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        const double mid = (pts[i].s + pts[i + 1].s) / 2; std::string q = h.mode;
        for (const auto& p : h.kinds) { if (p.first > mid) break; q = p.second.empty() ? h.mode : p.second; }
        if (q == "auto") { std::string& a = heard[(long)std::floor(mid)]; if (a.empty()) a = autoKind(chs, N, sr, on, std::floor(mid) + .5); q = a; }
        k.push_back(q);
    }
    return k;
}

inline double lineAt(const std::vector<Pt>& l, double t) {
    if (l.empty()) return 0;
    if (t <= l.front().t) return l.front().s;
    for (size_t i = 1; i < l.size(); i++) if (t <= l[i].t) return l[i - 1].s + (l[i].s - l[i - 1].s) * (t - l[i - 1].t) / std::max(1e-9, l[i].t - l[i - 1].t);
    return l.back().s;
}
// the line for the samples of an output that begins `from` seconds into it
inline std::vector<float> lineHops(const std::vector<Pt>& l, double from, size_t n, double sr) {
    std::vector<float> v(n / cxi::kLineHop + 1);
    for (size_t i = 0; i < v.size(); i++) v[i] = (float)lineAt(l, from + ((double)i + .5) * cxi::kLineHop / sr);
    return v;
}
// a sound moved along a pitch line, its length kept
inline Chs shiftLine(const std::vector<const float*>& chs, size_t N, double sr, const std::vector<Pt>& line, double formant, double from = 0) {
    const std::vector<float> v = lineHops(line, from, N, sr);
    Chs o = cx(chs, N, sr, {{0, 0}, {(double)N / sr, (double)N / sr}}, 0, formant, true, 0, &v);
    guard(o, peakAbs(chs, N)); return o;
}

// one kind over all of it
inline Chs stretchAs(const std::string& mode, const std::vector<const float*>& chs, size_t N, double sr, const std::vector<Pt>& pts, const How& h,
                     const std::vector<double>* on, double from, double peak) {
    const bool sung = !h.line.empty() || h.formant != 0;
    Chs o;
    if (mode == "cx") {
        std::vector<std::pair<double, double>> p; for (const Pt& x : pts) p.emplace_back(x.s, x.t);
        const bool one = sung && h.q != "h"; std::vector<float> v; if (one) v = lineHops(h.line, from, (size_t)js::round(pts.back().t * sr), sr);
        o = cx(chs, N, sr, p, 0, one ? h.formant : 0, true, h.q == "l" ? 1 : h.q == "h" ? 2 : 0, one ? &v : nullptr); guard(o, peak);
        if (one) return o;
    } else if (mode == "pitch" || mode == "repitch" || mode == "re-pitch") o = repitch(chs, N, sr, pts);
    else if (mode == "beats") {
        std::vector<double> own; if (!on) { own = onsets(chs[0], chs.size() > 1 ? chs[1] : chs[0], N, sr); on = &own; }
        WarpOpt w; w.bl = h.gap; w.be = h.env; o = beats(chs, N, sr, pts, on, w);
    } else {
        WarpOpt w; if (mode == "tex") { w.tex = true; w.g = h.grain; w.f = h.flux; } else if (mode == "ton") { w.ton = true; w.gs = h.tones == 1 ? 0 : h.tones; }
        o = smooth(chs, N, sr, pts, w);
    }
    if (!sung || o.empty()) return o;
    std::vector<const float*> x; for (auto& c : o) x.push_back(c.data());
    return shiftLine(x, o[0].size(), sr, h.line, h.formant, from);
}

// the sound after every hit dies away before the next one
inline void tighten(Chs& o, double sr, const std::vector<Pt>& pts, const std::vector<double>& on, double tight) {
    if (!(tight > 0) || o.empty()) return;
    std::vector<double> t; size_t g = 1;
    for (double s : on) { if (s < pts.front().s || s >= pts.back().s) continue; while (g + 1 < pts.size() && pts[g].s < s) g++; const Pt a = pts[g - 1], z = pts[g]; t.push_back((a.t + (z.t - a.t) * (s - a.s) / std::max(1e-9, z.s - a.s)) * sr); }
    const double N = (double)o[0].size(), up = .003 * sr;
    for (size_t i = 0; i < t.size(); i++) {
        const double a = t[i], z = i + 1 < t.size() ? t[i + 1] : N, L = std::max(1.0, z - a), hold = std::min(.03 * sr, L * .3); if (L < 2 * up) continue;
        for (double k = std::ceil(a); k < z && k < N; k++) {
            const double x = std::max(0.0, (k - a - hold) / (L - hold)); double v = std::pow(1 - x, tight * 5);
            if (z - k < up && i + 1 < t.size()) v += (1 - v) * (1 - (z - k) / up);  // the next hit comes in whole
            for (auto& c : o) c[(size_t)k] = (float)(c[(size_t)k] * v);
        }
    }
}

inline Chs stretch(const std::vector<const float*>& chs, size_t N, double sr, const std::vector<Pt>& pts, const How& h) {
    if (chs.empty() || pts.size() < 2) return {};
    bool beaty = h.tight > 0 || h.mode == "beats" || h.mode == "auto"; for (const auto& k : h.kinds) beaty = beaty || k.second == "beats" || k.second == "auto";
    const std::vector<double> on = beaty ? hitsOf(chs, N, sr, h) : std::vector<double>();
    const std::vector<std::string> K = kindsOf(chs, N, sr, pts, h, on);
    const bool sung = !h.line.empty() || h.formant != 0; const double peak = peakAbs(chs, N);
    // a piece that Complex would not stretch is the recording itself
    std::vector<char> dry(K.size(), 0); bool mixed = false;
    for (size_t i = 0; i < K.size(); i++) {
        dry[i] = !sung && K[i] == "cx" && std::fabs((pts[i + 1].s - pts[i].s) - (pts[i + 1].t - pts[i].t)) < 5e-4;
        mixed = mixed || dry[i] || !sameKind(K[i], K[0]);
    }
    if (!mixed) { Chs o = stretchAs(K[0], chs, N, sr, pts, h, &on, 0, peak); tighten(o, sr, pts, on, h.tight); return o; }
    const long M = (long)js::max(1, js::round(pts.back().t * sr)), X = std::lround(.008 * sr), S = (long)N;
    Chs out(chs.size(), std::vector<float>((size_t)M, 0.f));
    for (size_t i = 0; i < K.size();) {
        size_t e = i + 1; if (!dry[i]) while (e < K.size() && !dry[e] && sameKind(K[e], K[i])) e++;
        const long T0 = i ? std::lround(pts[i].t * sr) : 0, T1 = e < K.size() ? std::lround(pts[e].t * sr) : M;
        Chs part; long at = 0;  // the part's first sample in the output
        const double r0 = (pts[i + 1].s - pts[i].s) / std::max(1e-9, pts[i + 1].t - pts[i].t);
        if (dry[i]) at = std::lround(pts[i].t * sr) - std::lround(pts[i].s * sr);
        else {  // with half a second before and after it, so it has begun where it is heard
            const double r1 = (pts[e].s - pts[e - 1].s) / std::max(1e-9, pts[e].t - pts[e - 1].t);
            double before = std::min({.5, pts[i].t, pts[i].s / std::max(1e-9, r0)}); const double after = std::max(0.0, std::min(.5, ((double)N / sr - pts[e].s) / std::max(1e-9, r1)));
            at = (long)std::ceil((pts[i].t - before) * sr); before = std::max(0.0, pts[i].t - (double)at / sr);
            const long s0 = std::clamp<long>((long)std::floor((pts[i].s - before * r0) * sr), 0, S - 1), s1 = std::clamp<long>((long)std::ceil((pts[e].s + after * r1) * sr) + 1, s0 + 1, S);
            const double ds = (double)s0 / sr, dt = (double)at / sr;
            std::vector<Pt> p; if (before > 1e-6) p.push_back({pts[i].s - before * r0 - ds, 0});
            for (size_t k = i; k <= e; k++) p.push_back({pts[k].s - ds, pts[k].t - dt});
            if (after > 1e-6) p.push_back({pts[e].s + after * r1 - ds, pts[e].t + after - dt});
            std::vector<const float*> c; for (const float* x : chs) c.push_back(x + s0);
            std::vector<double> o; for (double x : on) if (x > ds && x < (double)s1 / sr) o.push_back(x - ds);
            part = stretchAs(K[i], c, (size_t)(s1 - s0), sr, p, h, &o, dt, peak);
        }
        for (size_t c = 0; c < out.size(); c++) {
            const float* x = dry[i] ? chs[c] : part[c].data(); const long n = dry[i] ? S : (long)part[c].size();
            for (long k = std::max(0L, i ? T0 - X : 0); k < std::min(M, T1); k++) {  // over from the piece before it just ahead of the marker: a hit on it stays whole
                const float v = k >= at && k - at < n ? x[k - at] : 0; float& w = out[c][(size_t)k];
                if (k >= T0) w = v; else { const float g = (float)(k - T0 + X) / (float)X; w += (v - w) * g; }
            }
        }
        i = e;
    }
    tighten(out, sr, pts, on, h.tight);
    return out;
}
inline Chs stretch(const std::vector<const float*>& chs, size_t N, double sr, const std::vector<Pt>& pts, const std::string& mode, const std::string& q) {
    How h; h.mode = mode; h.q = q; return stretch(chs, N, sr, pts, h);
}

}  // namespace aj
}  // namespace al
