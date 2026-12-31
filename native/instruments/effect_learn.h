// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// The part that learns an effect (docs/native-ui/changeable-copies.md): from what went into it and what came out, the responses
// that common/effect_shapes.h describes, by least squares. Two ways:
//   learnBent   the seven inputs with responses of kTaps frames: EQs, drives, amps, width
//   learnLong   one response as long as the effect rings, from each side to each side: rooms, plates, echoes. The sound that goes
//               in is two stretches of noise, the first on the left only, the second on the right only, silence after each.
// Offline, not for the audio thread.
#pragma once
#include <complex>
#include <functional>
#include <vector>

#include "../common/effect_shapes.h"
#include "../dsp/al_fft.h"

namespace al {
namespace fcopy {

using Vec = std::vector<float>;
struct Pair { Vec l, r; };
// h[side out][input], or for a long one h[side out][side in]
struct Learned { bool rings = false; std::vector<int> filters; std::vector<Vec> h[2]; double off = 0; };  // off: what is left over, dB under the effect's sound

inline double energy(const Vec& a, size_t from, size_t to) { double s = 0; for (size_t i = from; i < std::min(to, a.size()); i++) s += (double)a[i] * a[i]; return s; }

inline Vec convolved(const Vec& x, const Vec& h, size_t n) {   // the first n frames
    size_t N = 1; while (N < x.size() + h.size()) N <<= 1;
    dsp::RealFft<float> f(N); std::vector<std::complex<float>> A(N / 2 + 1), B(N / 2 + 1); Vec a(N, 0.f), b(N, 0.f);
    std::copy(x.begin(), x.end(), a.begin()); std::copy(h.begin(), h.end(), b.begin());
    f.forward(a.data(), A.data()); f.forward(b.data(), B.data());
    for (size_t i = 0; i < A.size(); i++) A[i] *= B[i];
    f.inverse(A.data(), a.data()); a.resize(n); return a;
}

// the inputs a side hears: the sound, the other side, and kCurves for each filter
inline std::vector<Vec> inputsOf(const Vec& own, const Vec& other, const std::vector<int>& filters, double sr) {
    std::vector<Vec> u{own, other}; float o[kCurves];
    for (int g : filters) {
        const size_t at = u.size(); u.resize(at + kCurves, Vec(own.size(), 0.f)); Bender b; b.init(g, sr);
        for (size_t i = 0; i < own.size(); i++) { b.step(own[i], o); for (int k = 0; k < kCurves; k++) u[at + (size_t)k][i] = o[k]; }
    }
    return u;
}

// which filters to bend behind: one after the other, each time the one that takes away most of what is left, summed over all the
// recordings (the places of the dials). y: one side of each
class FilterChoice {
public:
    static constexpr int N = 1024, F = N / 2 + 1;
    std::vector<int> choose(const Vec& own, const Vec& other, const std::vector<const Vec*>& ys, double sr) {
        const size_t n = own.size(), fr = n / N; dsp::RealFft<float> fft((size_t)N); Vec w((size_t)N), t((size_t)N);
        for (int i = 0; i < N; i++) w[(size_t)i] = (float)(.5 - .5 * std::cos(2 * 3.14159265358979323846 * (i + .5) / N));
        typedef std::vector<std::complex<float>> Spec;
        auto spec = [&](const Vec& x) { Spec X(fr * F); for (size_t f = 0; f < fr; f++) { for (int i = 0; i < N; i++) t[(size_t)i] = (f * N + (size_t)i < x.size() ? x[f * N + (size_t)i] : 0) * w[(size_t)i]; fft.forward(t.data(), &X[f * F]); } return X; };
        std::vector<int> all; for (int f = 0; f < kFilters; f++) all.push_back(f);
        std::vector<Spec> U; for (const Vec& x : inputsOf(own, other, all, sr)) U.push_back(spec(x));
        std::vector<Spec> Y; std::vector<double> strong; for (const Vec* y : ys) { Y.push_back(spec(*y)); double e = 1e-9; for (auto& z : Y.back()) e += std::norm(z); strong.push_back(e); }
        std::vector<int> got; std::vector<size_t> in{0, 1}; double was = 1e300;
        // Gram-Schmidt per bin: what is chosen is taken out of everything that is left
        auto takeOut = [&](size_t which) {
            const Spec q = U[which];
            for (int b = 0; b < F; b++) {
                double e = 0; for (size_t f = 0; f < fr; f++) e += std::norm(q[f * F + (size_t)b]);
                if (e < 1e-9) continue;
                auto clean = [&](Spec& X) { std::complex<double> p = 0; for (size_t f = 0; f < fr; f++) p += std::complex<double>(std::conj(q[f * F + (size_t)b]) * X[f * F + (size_t)b]); const std::complex<float> c(p / (e * 1.0001)); for (size_t f = 0; f < fr; f++) X[f * F + (size_t)b] -= c * q[f * F + (size_t)b]; };
                for (Spec& X : U) if (&X != &U[which]) clean(X);
                for (Spec& X : Y) clean(X);
            }
        };
        takeOut(0); takeOut(1);
        for (int g = 0; g < kGroups; g++) {
            int best = -1; double least = 1e300;
            for (int f = 0; f < kFilters; f++) {
                if (std::find(got.begin(), got.end(), f) != got.end()) continue;
                double left = 0;
                for (size_t k = 0; k < Y.size(); k++) {
                    // how much of what is left the group's curves explain, one after the other
                    std::vector<Spec> V(U.begin() + 2 + f * kCurves, U.begin() + 2 + (f + 1) * kCurves); Spec R = Y[k];
                    for (int c = 0; c < kCurves; c++) for (int b = 0; b < F; b++) {
                        double e = 0; for (size_t q = 0; q < fr; q++) e += std::norm(V[(size_t)c][q * F + (size_t)b]);
                        if (e < 1e-9) continue;
                        auto clean = [&](Spec& X) { std::complex<double> p = 0; for (size_t q = 0; q < fr; q++) p += std::complex<double>(std::conj(V[(size_t)c][q * F + (size_t)b]) * X[q * F + (size_t)b]); const std::complex<float> a(p / (e * 1.0001)); for (size_t q = 0; q < fr; q++) X[q * F + (size_t)b] -= a * V[(size_t)c][q * F + (size_t)b]; };
                        for (int d = c + 1; d < kCurves; d++) clean(V[(size_t)d]);
                        clean(R);
                    }
                    double e = 0; for (auto& z : R) e += std::norm(z); left += e / strong[k];
                }
                if (left < least) { least = left; best = f; }
            }
            if (g && least > was * .8) break;   // a group more has to be worth its work
            was = least; got.push_back(best);
            for (int c = 0; c < kCurves; c++) takeOut((size_t)(2 + best * kCurves + c));
        }
        return got;
    }
};

class BentLearner {
public:
    static constexpr int N = kTaps * 4, F = N / 2 + 1;
    BentLearner() : fft_((size_t)N) { win_.resize((size_t)N); for (int i = 0; i < N; i++) win_[(size_t)i] = (float)(.5 - .5 * std::cos(2 * 3.14159265358979323846 * (i + .5) / N)); }
    // the inputs are the same for every place of the dials: told once for each filter
    void inputs(const std::vector<Vec>& u, double hold = 1e-5) {
        u_ = &u; n_ = u[0].size(); ins_ = (int)u.size(); U_.clear();
        for (const Vec& x : u) U_.push_back(frames(x));
        const size_t fr = U_[0].size() / F;
        S_.assign((size_t)(F * ins_ * ins_), 0); L_.assign(S_.size(), 0);
        for (size_t t = 0; t < fr; t++) for (int b = 0; b < F; b++) for (int i = 0; i < ins_; i++) for (int j = 0; j <= i; j++)
            S_[at(b, i, j)] += std::complex<double>(std::conj(U_[(size_t)i][t * F + (size_t)b])) * std::complex<double>(U_[(size_t)j][t * F + (size_t)b]);
        double top = 0; for (int b = 0; b < F; b++) for (int i = 0; i < ins_; i++) top = std::max(top, S_[at(b, i, i)].real());
        for (int b = 0; b < F; b++) {   // Cholesky; each input is held back a little by its own strength
            std::complex<double> A[kMostInputs][kMostInputs];
            for (int i = 0; i < ins_; i++) for (int j = 0; j <= i; j++) A[i][j] = S_[at(b, i, j)];
            for (int i = 0; i < ins_; i++) A[i][i] += A[i][i].real() * hold + top * 1e-10;
            for (int j = 0; j < ins_; j++) {
                double d = A[j][j].real(); for (int k = 0; k < j; k++) d -= std::norm(A[j][k]);
                d = std::sqrt(std::max(d, top * 1e-13)); A[j][j] = d;
                for (int i = j + 1; i < ins_; i++) { std::complex<double> s = A[i][j]; for (int k = 0; k < j; k++) s -= A[i][k] * std::conj(A[j][k]); A[i][j] = s / d; }
            }
            for (int i = 0; i < ins_; i++) for (int j = 0; j <= i; j++) L_[at(b, i, j)] = A[i][j];
        }
    }
    // one side of what came out, kPre frames late already
    std::vector<Vec> learn(const Vec& y, int rounds, double* off = nullptr) {
        std::vector<Vec> h((size_t)ins_, Vec((size_t)kTaps, 0.f)); Vec left = y; left.resize(n_);
        const double all = energy(left, 0, n_) + 1e-12; double was = 1e300; std::vector<Vec> best = h;
        for (int it = 0; it <= rounds; it++) {
            const double e = energy(left, 0, n_);
            if (e < was) { was = e; best = h; } else break;
            if (it == rounds) break;
            const auto R = frames(left); const size_t fr = R.size() / F;
            std::vector<std::vector<std::complex<float>>> H((size_t)ins_, std::vector<std::complex<float>>((size_t)F));
            for (int b = 0; b < F; b++) {
                std::complex<double> p[kMostInputs] = {};
                for (int i = 0; i < ins_; i++) for (size_t t = 0; t < fr; t++) p[i] += std::complex<double>(std::conj(U_[(size_t)i][t * F + (size_t)b])) * std::complex<double>(R[t * F + (size_t)b]);
                for (int i = 0; i < ins_; i++) { for (int k = 0; k < i; k++) p[i] -= L_[at(b, i, k)] * p[k]; p[i] /= L_[at(b, i, i)].real(); }
                for (int i = ins_ - 1; i >= 0; i--) { for (int k = i + 1; k < ins_; k++) p[i] -= std::conj(L_[at(b, k, i)]) * p[k]; p[i] /= L_[at(b, i, i)].real(); }
                for (int i = 0; i < ins_; i++) H[(size_t)i][(size_t)b] = std::complex<float>(p[i]);
            }
            Vec t((size_t)N);
            left = y; left.resize(n_);
            for (int i = 0; i < ins_; i++) {
                fft_.inverse(H[(size_t)i].data(), t.data());
                for (int k = 0; k < kTaps; k++) h[(size_t)i][(size_t)k] += t[(size_t)k] * (k > kTaps * 3 / 4 ? (float)(kTaps - k) / (kTaps / 4) : 1.f);
                const Vec c = convolved((*u_)[(size_t)i], h[(size_t)i], n_);
                for (size_t k = 0; k < n_; k++) left[k] -= c[k];
            }
        }
        if (off) *off = 10 * std::log10(was / all);
        return best;
    }

private:
    size_t at(int b, int i, int j) const { return ((size_t)b * ins_ + (size_t)i) * ins_ + (size_t)j; }
    std::vector<std::complex<float>> frames(const Vec& x) {
        const size_t hop = N / 4, fr = (n_ + hop) / hop; std::vector<std::complex<float>> X(fr * F); Vec t((size_t)N);
        for (size_t f = 0; f < fr; f++) {
            const long a = (long)(f * hop) - N / 2;
            for (int i = 0; i < N; i++) { const long k = a + i; t[(size_t)i] = k >= 0 && k < (long)n_ && k < (long)x.size() ? x[(size_t)k] * win_[(size_t)i] : 0; }
            fft_.forward(t.data(), &X[f * F]);
        }
        return X;
    }
    dsp::RealFft<float> fft_;
    Vec win_;
    const std::vector<Vec>* u_ = nullptr; size_t n_ = 0; int ins_ = 0;
    std::vector<std::vector<std::complex<float>>> U_;
    std::vector<std::complex<double>> S_, L_;
};

// later by kPre frames, so that a response can begin before the sound
inline Vec late(const Vec& y, int by = kPre) { Vec o(y.size(), 0.f); for (size_t i = (size_t)by; i < y.size(); i++) o[i] = y[i - (size_t)by]; return o; }

// what a learned copy makes of a sound (the device does the same as it comes)
inline Pair played(const Learned& m, const Pair& x, double sr) {
    Pair o; const size_t n = x.l.size();
    for (int s = 0; s < 2; s++) {
        Vec y(n, 0.f);
        auto add = [&](const Vec& u, const Vec& h) { if (h.empty()) return; const Vec c = convolved(u, h, n); for (size_t i = 0; i < n; i++) y[i] += c[i]; };
        if (m.rings) { add(x.l, m.h[s][0]); add(x.r, m.h[s][1]); }
        else { const auto u = inputsOf(s ? x.r : x.l, s ? x.l : x.r, m.filters, sr); for (size_t k = 0; k < u.size(); k++) add(u[k], m.h[s][k]); }
        (s ? o.r : o.l) = std::move(y);
    }
    return o;
}
// how far two sounds are apart, dB under the first (0: as far as silence is)
inline double apart(const Pair& a, const Pair& b, size_t from, size_t to) {
    double d = 0; const double e = energy(a.l, from, to) + energy(a.r, from, to);
    for (size_t i = from; i < std::min(to, a.l.size()); i++) { const double p = a.l[i] - b.l[i], q = a.r[i] - b.r[i]; d += p * p + q * q; }
    return 10 * std::log10((d + 1e-12) / (e + 1e-12));
}

// everything for a short effect: the recordings ys of the same sound x (one for each place of the dials), each kPre frames late.
// The same filters for all of them, so that the responses can be blended. like: learned before for one of them, its filters fit, if it bends
inline std::vector<Learned> learnBent(const Pair& x, const std::vector<Pair>& ys, double sr, const std::function<bool(double)>& tell = {}, const Learned* like = nullptr) {
    std::vector<Learned> out(ys.size()); std::vector<int> filters; auto say = [&](double p) { return !tell || tell(p); };
    auto side = [&](int s, const std::vector<int>& f, int rounds) {
        const auto u = inputsOf(s ? x.r : x.l, s ? x.l : x.r, f, sr); BentLearner L; L.inputs(u); double worst = -300;
        for (size_t k = 0; k < ys.size(); k++) { double off; out[k].h[s] = L.learn(s ? ys[k].r : ys[k].l, rounds, &off); out[k].filters = f; out[k].off = s ? std::max(out[k].off, off) : off; worst = std::max(worst, off); }
        return worst;
    };
    if (like && !like->filters.empty()) { side(0, like->filters, 3); if (say(.5)) side(1, like->filters, 3); return out; }
    const double plain = std::max(side(0, {}, 3), side(1, {}, 3));
    if (plain < -45 || !say(.1)) return out;   // nothing bends here: an EQ, a cabinet, width
    std::vector<const Vec*> some; for (size_t k = 0; k < ys.size(); k += std::max<size_t>(1, ys.size() / 4)) some.push_back(&ys[k].l);
    filters = FilterChoice().choose(x.l, x.r, some, sr);
    if (!say(.4)) return out;
    double least = 1e300; int turn = 0;
    for (int t = 0; t < kTurns; t++) {
        std::vector<int> f = filters; for (int& q : f) q += t * 100;
        const auto u = inputsOf(x.l, x.r, f, sr); BentLearner L; L.inputs(u); double sum = 0;
        for (const Vec* y : some) { double off; L.learn(*y, 1, &off); sum += std::pow(10, off / 10); }
        if (sum < least * .97) { least = sum; turn = t; }
        if (!say(.4 + .3 * (t + 1) / kTurns)) return out;
    }
    for (int& q : filters) q += turn * 100;
    side(0, filters, 3); if (say(.85)) side(1, filters, 3);
    return out;
}

// x: noise from 0 to `noise` frames on the left alone, silence until `half`, then the same on the right. y: what came out
inline Learned learnLong(const Pair& x, const Pair& y, size_t noise, size_t half, size_t taps) {
    Learned m; m.rings = true; const size_t n = half; size_t N = 1; while (N < n + noise) N <<= 1;
    dsp::RealFft<double> f(N); std::vector<std::complex<double>> X(N / 2 + 1), Y(N / 2 + 1); std::vector<double> t(N);
    for (int s = 0; s < 2; s++) m.h[s].resize(2);
    for (int in = 0; in < 2; in++) {
        const Vec& q = in ? x.r : x.l; const size_t a = in ? half : 0;
        std::fill(t.begin(), t.end(), 0.0); for (size_t i = 0; i < noise; i++) t[i] = q[a + i]; f.forward(t.data(), X.data());
        double top = 0; for (auto& z : X) top = std::max(top, std::norm(z));
        for (int s = 0; s < 2; s++) {
            const Vec& o = s ? y.r : y.l; std::fill(t.begin(), t.end(), 0.0);
            for (size_t i = 0; i + (size_t)kPre < n && a + i < o.size(); i++) t[i + (size_t)kPre] = o[a + i];
            f.forward(t.data(), Y.data());
            for (size_t k = 0; k < Y.size(); k++) Y[k] = Y[k] * std::conj(X[k]) / (std::norm(X[k]) + top * 1e-7);
            f.inverse(Y.data(), t.data());
            Vec h(taps); const size_t fade = taps / 10; for (size_t i = 0; i < taps; i++) h[i] = (float)(t[i] * (i + fade > taps ? (double)(taps - i) / fade : 1));
            m.h[s][(size_t)in] = std::move(h);
        }
    }
    return m;
}

// what every one of them has at its end that is not heard goes: all responses as long as the longest needs, in blocks of 256
inline void trim(std::vector<Learned>& all, double under = -66) {
    size_t n = 256;
    for (const Learned& m : all) {
        size_t len = 0; double e = 0; for (auto& s : m.h) for (const Vec& h : s) { len = std::max(len, h.size()); e += energy(h, 0, h.size()); }
        const double most = e * std::pow(10, under / 10); double left = 0; size_t k = len;
        while (k > 0) { double d = 0; for (auto& s : m.h) for (const Vec& h : s) if (k <= h.size()) d += (double)h[k - 1] * h[k - 1]; if (left + d > most) break; left += d; k--; }
        n = std::max(n, (k + 255) / 256 * 256);
    }
    for (Learned& m : all) for (auto& s : m.h) for (Vec& h : s) if (h.size() > n) { h.resize(n); for (size_t i = 0; i < 64; i++) h[n - 1 - i] *= (float)i / 64; }
}

}  // namespace fcopy
}  // namespace al
