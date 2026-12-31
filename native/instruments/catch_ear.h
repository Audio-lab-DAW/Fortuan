// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Catch's ear (30 Dec 2026): which notes sound in a sound, how loud each is and where its pitch is right now, 200 times a second.
// Any instrument: a small network of our own, trained on free guitar recordings and on Fortuan's own instruments
// (tools/catch-lab: how it was trained, what it was measured on).
//
//   Hear     the sound, mono, at 22050 Hz. Every 110 frames (5 ms) three pictures of the newest 186, 46 and 12 ms: the long one
//            tells low notes apart, the short one hears the hit.
//   Decide   the network (two dense layers, a gated memory, one dense layer) says for each of 69 notes (E1 to C7): was it struck
//            10, 15, 20 or 30 ms ago, and does it sound now.
//   Follow   each note's level and pitch come from its own overtones, those that no other sounding note covers. The pitch is read
//            from how far the phase of an overtone turns in one step, so a bend is followed in about 20 ms.
//   Carry    a note that is bent into its neighbour stays the same note.
// Nothing allocates after make(); step() runs on the audio thread.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include "../dsp/al_fft.h"
#include "crx_nn.h"

namespace al {
namespace ear {

constexpr double kRate = 22050;
constexpr int kHop = 110, kLow = 28, kNotes = 69, kMost = 8, kOver = 24;   // kMost: notes at a time, kOver: overtones kept of each
inline double hz(double note) { return 440 * std::exp2((note - 69) / 12); }

// the network's numbers, compiled in (catch_net.cpp)
const uint32_t* netWords(unsigned long& bytes);

struct Net {
    int nf = 0, M = 0, H = 0, heads = 0; std::vector<float> mu, inv; crx::Mat a0, a1, ih, hh, o; std::vector<float> b0, b1, bi, bh, bo;
    static std::shared_ptr<const Net> get() {
        static const std::shared_ptr<const Net> one = [] { auto n = std::make_shared<Net>(); unsigned long b = 0; const uint32_t* w = netWords(b); if (!n->read(reinterpret_cast<const char*>(w), b)) n->nf = 0; return n; }();
        return one;
    }
    // "CTC1", then nf, M, H, heads; mu and sd; every matrix with one scale a row and its numbers in 8 bits; the offsets as floats
    bool read(const char* p, size_t n) {
        const char* end = p + n; int32_t h[4];
        auto take = [&](void* to, size_t c) { if ((size_t)(end - p) < c) return false; std::memcpy(to, p, c); p += c; return true; };
        char m[4]; if (!p || !take(m, 4) || std::memcmp(m, "CTC1", 4) || !take(h, 16)) return false;
        nf = h[0]; M = h[1]; H = h[2]; heads = h[3]; if (nf < 1 || nf > 1024 || M < 1 || M > 2048 || H < 1 || H > 2048 || heads < 2 || heads > 8) return false;
        mu.resize((size_t)nf); inv.resize((size_t)nf); if (!take(mu.data(), 4 * mu.size()) || !take(inv.data(), 4 * inv.size())) return false;
        for (float& v : inv) v = 1 / v;
        auto mat = [&](crx::Mat& w, int r, int c) {
            std::vector<float> s((size_t)r), f((size_t)r * (size_t)c); std::vector<int8_t> q(f.size());
            if (!take(s.data(), 4 * s.size()) || !take(q.data(), q.size())) return false;
            for (size_t i = 0; i < f.size(); i++) f[i] = (float)q[i] * s[i / (size_t)c];
            w.make(r, c, f.data()); return true;
        };
        auto vec = [&](std::vector<float>& v, int r) { v.resize((size_t)r); return take(v.data(), 4 * v.size()); };
        return mat(a0, M, nf) && mat(a1, H, M) && mat(ih, 3 * H, H) && mat(hh, 3 * H, H) && mat(o, heads * kNotes, 2 * H)
            && vec(b0, M) && vec(b1, H) && vec(bi, 3 * H) && vec(bh, 3 * H) && vec(bo, heads * kNotes);
    }
};

struct Heard {            // one sounding note
    bool on = false; int note = 0;         // the key it is nearest to
    uint32_t id = 0; int age = 0;          // steps since it was struck
    float level = 0, bend = 0;             // its loudness (the peak of a wave as loud), semitones off its key
    float over[kOver] = {};                // how its overtones share the loudness (their squares add up to 1)
    double sure = 0;                       // how clearly it sounds, 0 to 1
};
struct Strike { int slot = -1; int late = 0; };   // which note began, and how many steps ago (0: no hit was heard, it is simply there)

struct Ear {
    struct View { int N = 0; std::vector<float> win; std::vector<float> sum; std::unique_ptr<dsp::RealFft<float>> fft; std::vector<std::complex<float>> X, was; std::vector<float> pw;
                  struct Band { int at, n, w; }; std::vector<Band> bands; std::vector<float> weights; };
    View view[3]; std::vector<float> ring, line, feat; int w = 0; long steps = 0;
    std::shared_ptr<const Net> net; crx::Buf x0, x1, cat, h; std::vector<float> gi, gh, out;
    float struck[kNotes] = {}, sounds[kNotes] = {}; int since[kNotes] = {};    // how surely it was struck (1: enough) and how many steps ago
    int run[kNotes] = {}, low[kNotes] = {}; bool armed[kNotes] = {};
    Heard note[kMost]; Strike strike[kMost]; int strikes = 0; uint32_t ids = 0;
    double loud = 0, heardFor = 0, up = 1 / 400.0, down = 1 / 1200.0; float hop = 0, lately[8] = {}, top = 0; int quiet = 1000000; bool resting = true;
    // settings
    double gate = 1e-3, thr = 1, sound = .5; int hold = 2;                       // thr: 1 as measured best, less hears more

    void make() {
        net = Net::get();
        auto fill = [&](View& v, int N, double f0, int per, int n) {
            v.N = N; const int L = std::min(128, N / 2); v.win.resize((size_t)N); double s = 0;
            for (int i = 0; i < N - L; i++) v.win[(size_t)i] = (float)(.5 - .5 * std::cos(M_PI * i / (N - L)));
            for (int i = 0; i < L; i++) v.win[(size_t)(N - L + i)] = (float)(.5 + .5 * std::cos(M_PI * i / L));
            for (float q : v.win) s += q;
            for (float& q : v.win) q = (float)(q / s * 2);
            v.sum.assign((size_t)N / kHop + 2, 1); double c = 0;                  // the share of a tone that began k steps ago
            for (int i = N - 1, k = 0; i >= 0; i--) { c += v.win[(size_t)i] / 2; if ((N - i) % kHop == 0) v.sum[(size_t)++k] = (float)c; }
            v.fft = std::make_unique<dsp::RealFft<float>>((size_t)N); v.X.assign((size_t)N / 2 + 1, {}); v.was = v.X; v.pw.assign((size_t)N / 2 + 1, 0.f);
            const double r = std::exp2(1.0 / per);
            for (int k = 0; k < n; k++) {
                const double c0 = f0 * std::exp2((double)k / per), wd = std::max(c0 * (r - 1), kRate / N); View::Band b{0, 0, (int)v.weights.size()}; bool first = true;
                for (int i = 0; i <= N / 2; i++) { const double g = 1 - std::fabs(i * kRate / N - c0) / wd; if (g <= 0) continue; if (first) { b.at = i; first = false; } v.weights.push_back((float)g); b.n++; }
                v.bands.push_back(b);
            }
        };
        fill(view[0], 4096, 75, 24, 138); fill(view[1], 1024, 150, 12, 70); fill(view[2], 256, 400, 4, 18);
        size_t nf = 0; for (auto& v : view) nf += v.bands.size();
        ring.assign(4096, 0.f); line.assign(4096, 0.f); feat.assign(nf, 0.f);
        if (net->nf != (int)nf) return;                                          // no network: it hears nothing
        const int H = net->H; x0.make(crx::padTo(net->nf)); x1.make(crx::padTo(net->M)); cat.make(crx::padTo(2 * H)); h.make(crx::padTo(H));
        gi.assign((size_t)(3 * H), 0.f); gh = gi; out.assign((size_t)(net->heads * kNotes), 0.f);
        reset();
    }
    bool works() const { return !out.empty(); }
    void reset() {
        std::fill(ring.begin(), ring.end(), 0.f); if (h.p) std::memset(h.p, 0, sizeof(float) * (size_t)h.n);
        for (auto& v : view) std::fill(v.X.begin(), v.X.end(), std::complex<float>{});
        for (int k = 0; k < kNotes; k++) { run[k] = low[k] = 0; armed[k] = true; struck[k] = sounds[k] = 0; }
        for (auto& n : note) n = Heard{};
        strikes = 0; loud = heardFor = 0; quiet = 1000000; resting = true;
    }
    int count() const { int n = 0; for (auto& q : note) n += q.on; return n; }

    // the next 110 frames at 22050 Hz
    void step(const float* x) {
        double e = 0; for (int i = 0; i < kHop; i++) { ring[(size_t)w] = x[i]; w = (w + 1) & 4095; e += (double)x[i] * x[i]; }
        e /= kHop; hop = (float)std::sqrt(e); strikes = 0; steps++;
        lately[steps & 7] = hop; top = *std::max_element(lately, lately + 8);          // no note is louder than all of it
        quiet = hop > gate ? 0 : std::min(quiet + 1, 1000000);
        if (quiet > 60 && !count()) { if (!resting) { const auto keep = ring; const double l = loud, f = std::min(heardFor, 200.0); reset(); ring = keep; loud = l; heardFor = f; } return; }   // rests: nothing to hear
        resting = false;
        if (!works()) return;
        // how loud this player plays: the network was taught at one loudness
        if (hop > gate) { heardFor += 1; const double c = std::max(1 / heardFor, e > loud ? up : down); loud += (e - loud) * c; }
        const float g = (float)(.05 / std::sqrt(std::max(loud, 1e-9)));
        size_t f = 0;
        for (auto& v : view) {
            const int from = 4096 - v.N; for (int i = 0; i < v.N; i++) line[(size_t)i] = ring[(size_t)((w + from + i) & 4095)] * v.win[(size_t)i];
            std::swap(v.X, v.was); v.fft->forward(line.data(), v.X.data());
            for (size_t i = 0; i < v.pw.size(); i++) v.pw[i] = dsp::power(v.X[i]);
            for (auto& b : v.bands) { float s = 0; const float *a = &v.weights[(size_t)b.w], *p = &v.pw[(size_t)b.at]; for (int i = 0; i < b.n; i++) s += a[i] * p[i]; feat[f++] = std::log(1e-4f + g * std::sqrt(s)); }
        }
        think(); follow(); decide();
    }

private:
    void think() {
        const Net& n = *net; const int H = n.H;
        for (int i = 0; i < n.nf; i++) x0.p[i] = (feat[(size_t)i] - n.mu[(size_t)i]) * n.inv[(size_t)i];
        n.a0.apply(x0.p, n.b0.data(), x1.p); for (int i = 0; i < n.M; i++) if (x1.p[i] < 0) x1.p[i] = 0;
        n.a1.apply(x1.p, n.b1.data(), cat.p); for (int i = 0; i < H; i++) if (cat.p[i] < 0) cat.p[i] = 0;
        // the memory reads the same numbers from a buffer whose padding is zero
        float* in = cat.p; std::memset(cat.p + H, 0, sizeof(float) * (size_t)(cat.n - H));
        n.ih.apply(in, n.bi.data(), gi.data()); n.hh.apply(h.p, n.bh.data(), gh.data());
        for (int j = 0; j < H; j++) {
            const float r = crx::sigm(gi[(size_t)j] + gh[(size_t)j]), z = crx::sigm(gi[(size_t)(H + j)] + gh[(size_t)(H + j)]);
            const float c = std::tanh(gi[(size_t)(2 * H + j)] + r * gh[(size_t)(2 * H + j)]);
            h.p[j] = (1 - z) * c + z * h.p[j]; cat.p[H + j] = h.p[j];
        }
        n.o.apply(cat.p, n.bo.data(), out.data());
        // it answers three times, 15, 20 and 30 ms after the strike, each time more surely: the first answer that is sure enough counts
        static constexpr double kNeed[3] = {.6, .5, .4}; static constexpr int kSteps[3] = {3, 4, 6}; const int last = (n.heads - 1) * kNotes;
        for (int k = 0; k < kNotes; k++) {
            sounds[k] = crx::sigm(out[(size_t)(last + k)]); struck[k] = 0;
            for (int j = 0; j < 3; j++) { const float p = crx::sigm(out[(size_t)((j + 1) * kNotes + k)]) / (float)kNeed[j]; if (p > struck[k]) { struck[k] = p; since[k] = kSteps[j]; } }
        }
    }
    double at(const Heard& n) const { return n.note + n.bend; }
    // overtone c of a view: how loud, and how many cents beside `hzAt`
    float tone(const View& v, double hzAt, double& cents) const {
        const double b = hzAt * v.N / kRate; const int lo = std::max(1, (int)std::lround(b - std::max(1.0, .03 * b))), hi = std::min(v.N / 2 - 1, (int)std::lround(b + std::max(1.0, .03 * b)));
        int k = lo; for (int i = lo; i <= hi; i++) if (v.pw[(size_t)i] > v.pw[(size_t)k]) k = i;
        const std::complex<float> t = v.X[(size_t)k] * std::conj(v.was[(size_t)k]);   // the turn in one step
        const double due = 2 * M_PI * hzAt * kHop / kRate, is = std::atan2((double)t.imag(), (double)t.real()); const double off = std::remainder(is - due, 2 * M_PI);
        const double f = hzAt + off * kRate / (2 * M_PI * kHop); cents = f > 0 ? 1200 * std::log2(f / hzAt) : 0;
        return std::sqrt(v.pw[(size_t)k]);
    }
    void follow() {
        for (auto& n : note) if (n.on) measure(n);
    }
    void measure(Heard& n) {
        n.age++;
        const double base = hz(at(n)); float amp[kOver] = {}; bool clear[kOver] = {}; double best = 0, turn = 0; int free = 0;
        for (int o = 0; o < kOver; o++) {
            const double f = base * (o + 1); if (f > 9000) break;
            double away = 1e9; for (auto& m : note) if (m.on && &m != &n) { const double b = hz(at(m)), q = std::max(1.0, std::round(f / b)); if (q <= 16) away = std::min(away, std::fabs(f - q * b)); }
            const bool quick = away > 60 && base > 90 && o < 12; const View& v = view[quick ? 1 : 0]; double c = 0;
            const float a = tone(v, f, c) / std::max(.08f, v.sum[(size_t)std::min<int>(n.age, (int)v.sum.size() - 1)]);
            clear[o] = quick || away > 14; amp[o] = a; free += clear[o];
            const double sure = a * (o + 1) * (clear[o] ? 1 : .05) * (quick ? 1 : .7);
            if (o < 6 && std::fabs(c) < 90 && sure > best) { best = sure; turn = c; }
        }
        // its loudness from the overtones that are its own, by the share they have in it
        double got = 0, share = 0, all = 0; for (int o = 0; o < kOver; o++) if (clear[o] || !free) { got += (double)amp[o] * amp[o]; share += (double)n.over[o] * n.over[o]; }
        const double l = std::min(std::sqrt(got / std::max(share, .05)), 1.7 * top);
        const float c = n.age < 6 ? .6f : .3f; n.level += ((float)l - n.level) * c;
        const float k = n.age < 12 ? .25f : .04f;                                  // the colour settles, then follows slowly
        for (int o = 0; o < kOver; o++) { if ((clear[o] || !free) && l > 1e-7) n.over[o] += (std::min(1.f, (float)(amp[o] / l)) - n.over[o]) * k; all += (double)n.over[o] * n.over[o]; }
        for (float& q : n.over) q = (float)(q / std::sqrt(std::max(all, 1e-9)));
        if (n.age > 5) n.bend = std::clamp(n.bend + (float)(std::clamp(turn, -40.0, 40.0) / 100) * .3f, -1.4f, 1.4f);
    }
    int slotOf(int k) const { for (int i = 0; i < kMost; i++) if (note[i].on && note[i].note == k) return i; return -1; }
    void end(int i) { note[i].on = false; }
    void begin(int k, int late) {
        int i = slotOf(k); float keep = 0;
        if (i < 0) for (int j = 0; j < kMost; j++) if (!note[j].on) { i = j; break; }
        if (i < 0) { i = 0; for (int j = 1; j < kMost; j++) if (note[j].level < note[i].level) i = j; }
        if (note[i].on) keep = note[i].level;
        Heard& n = note[i]; const bool again = n.on && n.note == k; const Heard was = n; n = Heard{}; n.on = true; n.note = k; n.id = ++ids; n.age = std::max(1, late - 1);
        if (again) { std::memcpy(n.over, was.over, sizeof n.over); n.bend = was.bend; n.age += 40; }   // the picture is full of it already
        else { double s = 0; for (int o = 0; o < kOver; o++) { n.over[o] = 1.f / (float)(o + 1); s += (double)n.over[o] * n.over[o]; } for (float& q : n.over) q = (float)(q / std::sqrt(s)); }
        n.level = again ? keep : 0; measure(n); if (!again) { n.level = std::min(n.level / .6f, 1.5f * hop * 1.414f + 1e-6f); }
        for (int q = 0; q < strikes; q++) if (strike[q].slot == i) return;
        if (strikes < kMost) strike[strikes++] = {i, late};
    }
    void decide() {
        for (int k = 0; k < kNotes; k++) {
            const float p = struck[k], a = sounds[k]; if (p < thr * .6) armed[k] = true;
            run[k] = a > sound ? run[k] + 1 : 0; low[k] = a < .3 ? low[k] + 1 : 0;
            int i = slotOf(k + kLow); if (i >= 0) { note[i].sure = a; if (low[k] > 5 && std::fabs(note[i].bend) < .45f) { end(i); i = -1; } }
            const bool hit = p > thr && armed[k], there = i < 0 && run[k] >= hold; if (!hit && !there) continue;
            armed[k] = false;
            if (quiet > 20) continue;
            if (i < 0) {                                                          // a neighbour bent up or down into this key?
                bool came = false;
                for (int j = 0; j < kMost && !came; j++) { Heard& n = note[j]; const int d = k + kLow - n.note; if (!n.on || std::abs(d) > 1 || !d || n.age < 8 || n.bend * d < .3f || (hit && p > 1.7)) continue;
                    n.note += d; n.bend -= (float)d; low[k] = -8; came = true; }
                if (came) continue;
            }
            low[k] = -8; begin(k + kLow, hit ? since[k] : 0);
        }
        for (int i = 0; i < kMost; i++) if (note[i].on) {                          // bent out of its key and nobody took over
            Heard& n = note[i]; if (std::fabs(n.bend) > .75f) { const int d = n.bend > 0 ? 1 : -1; if (slotOf(n.note + d) < 0) { n.note += d; n.bend -= (float)d; if (n.note - kLow >= 0 && n.note - kLow < kNotes) low[n.note - kLow] = -8; } else end(i); }
            if (n.note < kLow || n.note >= kLow + kNotes || (n.level < gate * .2 && n.age > 20)) end(i);
        }
    }
};

// from the song's rate to 22050 Hz: a 48-tap sinc, 0.5 ms late at 48 kHz, straight to 9.5 kHz
struct Down {
    static constexpr int kPhases = 64; int taps = 48; double ratio = 1, at = 0; std::vector<float> k, z; int w = 0, mask = 255;
    void make(double sr) {
        ratio = sr / kRate; taps = std::max(32, (int)std::ceil(22 * ratio)); taps += taps & 1; int n = 256; while (n < 2 * taps) n *= 2; mask = n - 1; z.assign((size_t)n, 0.f); k.assign((size_t)(taps * (kPhases + 1)), 0.f); at = 0; w = 0;
        const double fc = std::min(.5, 10300 / sr);
        for (int p = 0; p <= kPhases; p++) { double s = 0; for (int i = 0; i < taps; i++) { const double t = i - taps / 2 + (double)p / kPhases, u = t / (taps / 2.0); const double v = (t == 0 ? 2 * fc : std::sin(2 * M_PI * fc * t) / (M_PI * t)) * (std::fabs(u) < 1 ? .42 + .5 * std::cos(M_PI * u) + .08 * std::cos(2 * M_PI * u) : 0); k[(size_t)(p * taps + i)] = (float)v; s += v; } for (int i = 0; i < taps; i++) k[(size_t)(p * taps + i)] /= (float)s; }
    }
    // one frame in; true: `y` is the next frame at 22050
    bool push(float x, float& y) {
        w = (w + 1) & mask; z[(size_t)w] = x; at += 1; if (at < ratio) return false;
        at -= ratio;                                                              // the wanted moment lies `at` frames before the newest one
        const int p = std::min(kPhases, (int)std::lround(at * kPhases)); const float* c = &k[(size_t)(p * taps)]; float s = 0;
        for (int i = 0; i < taps; i++) s += c[i] * z[(size_t)((w - taps + i) & mask)];
        y = s; return true;
    }
    double late() const { return taps / 2.0; }                                    // in frames of the song's rate
};

}  // namespace ear
}  // namespace al
