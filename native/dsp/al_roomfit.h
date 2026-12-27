// Room correction: what a room does to a loudspeaker, measured with a microphone at a few spots, and the few bells that
// put it right. Plain sums on numbers: no sound card, no threads. Not for the sound thread.
//   std::vector<float> s = room::sweep(rate);            play it, record at the same time and room::kTail seconds longer
//   room::Spot a = room::measure(recorded, rate);        a.fault says in one word why a spot can't be used
//   (two sound cards at two rates: give both the same top, the lower one's topHz)
//   room::Fit f = room::fit({a, b, c}, rate, options);   bells for the output's equalizer, and f.trim dB before them
// What it does not do, on purpose: fill a hole that is there at one spot only or is narrow (a boost there costs power and
// is heard as wrong at every other spot), lift what the speaker can't play, or bend the highs as much as the bass.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "al_fft.h"

namespace al {
namespace room {

constexpr double kSweep = 6, kTail = 2.5, kLow = 20, kPi = 3.14159265358979323846;
constexpr int kPoints = 241;                                                   // 20 Hz to 20 kHz, 24 to an octave
inline double pointHz(int i) { return kLow * std::pow(1000.0, i / (double)(kPoints - 1)); }
inline double topHz(double rate) { return std::min(20000.0, rate * 0.45); }

struct Bell { double hz, db, q; };
enum class Fault { none, silent, quiet, clipped };                              // nothing came in, too much noise, too loud
struct Spot { Fault fault = Fault::silent; double lateMs = 0, clear = 0; std::vector<double> db, clean; };   // clear: dB over the noise, in the middle
struct Options { double bass = 3, tilt = -0.6, most = 4; int bells = 10; };    // target: dB more below 80 Hz, dB an octave above 1 kHz; most: largest boost
struct Fit { bool ok = false; std::vector<Bell> bells; double trim = 0, low = 20; std::vector<double> before, after, target; };

inline double bellDb(const Bell& b, double hz, double rate) {
    const double w = 2 * kPi * b.hz / rate, c = std::cos(w), al = std::sin(w) / (2 * b.q), A = std::pow(10, b.db / 40), x = 2 * kPi * hz / rate;
    const auto power = [&](double p, double q, double r) { const double re = p + q * std::cos(x) + r * std::cos(2 * x), im = q * std::sin(x) + r * std::sin(2 * x); return re * re + im * im; };
    return 10 * std::log10(power(1 + al * A, -2 * c, 1 - al * A) / power(1 + al / A, -2 * c, 1 - al / A));
}

// from 20 Hz up, each octave equally long, the ends faded. level: quiet on purpose, the sums lift it out of the noise
inline std::vector<float> sweep(double rate, double level = 0.1, double top = 0) {
    const size_t n = (size_t)(kSweep * rate); std::vector<float> s(n); const double L = std::log((top > 0 ? top : topHz(rate)) / kLow), in = rate * 0.05, out = rate * 0.02;
    for (size_t i = 0; i < n; i++) {
        const double p = 2 * kPi * kLow * kSweep / L * (std::exp(i / (double)n * L) - 1), a = std::min(1.0, i / in), b = std::min(1.0, (n - 1 - i) / out);
        s[i] = (float)(level * std::sin(p) * (0.5 - 0.5 * std::cos(kPi * a)) * (0.5 - 0.5 * std::cos(kPi * b)));
    }
    return s;
}

inline Spot measure(const std::vector<float>& rec, double rate, double topOf = 0) {
    if (!(topOf > 0)) topOf = topHz(rate);
    Spot r; const std::vector<float> s = sweep(rate, 1, topOf);
    if (rec.size() < s.size()) return r;
    double most = 0; size_t full = 0;
    for (float v : rec) { most = std::max(most, (double)std::fabs(v)); full += std::fabs(v) >= 0.999f; }
    if (most < 1e-5) return r;
    if (full > 8) { r.fault = Fault::clipped; return r; }
    size_t n = 1; while (n < rec.size() + s.size()) n *= 2;
    dsp::RealFft<double> f(n); std::vector<double> x(n, 0.0); std::vector<std::complex<double>> S(f.bins()), R(f.bins());
    std::copy(s.begin(), s.end(), x.begin()); f.forward(x.data(), S.data());
    std::fill(x.begin(), x.end(), 0.0); std::copy(rec.begin(), rec.end(), x.begin()); f.forward(x.data(), R.data());
    const double lo = kLow * n / rate, hi = topOf * n / rate; double top = 0;
    for (size_t k = (size_t)lo; k < hi; k++) top = std::max(top, dsp::power(S[k]));
    for (size_t k = 0; k < R.size(); k++) R[k] = k < lo * 0.7 || k > hi * 1.05 ? 0 : R[k] * std::conj(S[k]) / (dsp::power(S[k]) + top * 1e-7);
    f.inverse(R.data(), x.data());                                             // now: the room's answer to one click
    const size_t reach = std::min(n, (size_t)(1.0 * rate)); size_t at = 0;
    for (size_t i = 0; i < reach; i++) if (std::fabs(x[i]) > std::fabs(x[at])) at = i;
    for (size_t i = 0; i < at; i++) if (std::fabs(x[i]) > 0.5 * std::fabs(x[at])) { at = i; break; }   // the direct sound, not a stronger reflection
    r.lateMs = at / rate * 1000;
    // the answer itself for 0.6 s, and as much of what comes long after it: that is only noise
    const size_t len = (size_t)(0.6 * rate), pre = (size_t)(0.004 * rate); size_t m = 1; while (m < len) m *= 2;
    dsp::RealFft<double> g(m); std::vector<double> y(m); std::vector<std::complex<double>> Y(g.bins());
    const auto spectrum = [&](size_t from) {
        std::fill(y.begin(), y.end(), 0.0);
        for (size_t i = 0; i < len; i++) {
            const double w = i < pre ? 0.5 - 0.5 * std::cos(kPi * i / pre) : i > len / 2 ? 0.5 + 0.5 * std::cos(kPi * (i - len / 2.0) / (len / 2.0)) : 1;
            y[i] = x[(from + n - pre + i) % n] * w;
        }
        g.forward(y.data(), Y.data()); std::vector<double> p(kPoints);
        for (int k = 0; k < kPoints; k++) {                                    // smoothed: a twelfth of an octave in the bass, a third in the highs
            const double hz = pointHz(k), wide = 1 / (hz < 200 ? 24.0 : hz > 2000 ? 6.0 : 24 - 18 * std::log(hz / 200) / std::log(10.0));
            const double a = hz * std::pow(2, -wide) * m / rate, b = hz * std::pow(2, wide) * m / rate; double sum = 0, weight = 0;
            for (size_t j = (size_t)std::max(0.0, std::floor(a)); j <= b + 1 && j < Y.size(); j++) {
                const double w = std::max(0.0, std::min(b, j + 0.5) - std::max(a, j - 0.5)); sum += w * dsp::power(Y[j]); weight += w;
            }
            p[(size_t)k] = weight > 0 ? sum / weight : 0;
        }
        return p;
    };
    const std::vector<double> p = spectrum(at), z = spectrum(at + (size_t)(1.4 * rate)); std::vector<double> mid;
    for (int k = 0; k < kPoints; k++) {
        r.db.push_back(10 * std::log10(p[(size_t)k] + 1e-20)); r.clean.push_back(10 * std::log10((p[(size_t)k] + 1e-20) / (z[(size_t)k] + 1e-20)));
        if (pointHz(k) > 100 && pointHz(k) < 8000) mid.push_back(r.clean.back());
    }
    std::nth_element(mid.begin(), mid.begin() + mid.size() / 2, mid.end()); r.clear = mid[mid.size() / 2];
    r.fault = r.clear < 12 ? Fault::quiet : Fault::none;
    return r;
}

inline Fit fit(const std::vector<Spot>& spots, double rate, const Options& o = {}) {
    Fit r; const size_t N = kPoints; std::vector<const Spot*> use;
    for (const Spot& s : spots) if (s.fault == Fault::none && s.db.size() == N) use.push_back(&s);
    if (use.empty()) return r;
    std::vector<double> avg(N), spread(N), want(N), weight(N, 1), have(N, 0); std::vector<double> level;
    for (const Spot* s : use) { double a = 0; int c = 0; for (size_t k = 0; k < N; k++) if (pointHz((int)k) > 300 && pointHz((int)k) < 3000) a += s->db[k], c++; level.push_back(a / c); }
    for (size_t k = 0; k < N; k++) {
        double p = 0, m = 0, v = 0;
        for (size_t i = 0; i < use.size(); i++) { const double d = use[i]->db[k] - level[i]; p += std::pow(10, d / 10); m += d; }
        m /= (double)use.size(); for (size_t i = 0; i < use.size(); i++) v += std::pow(use[i]->db[k] - level[i] - m, 2);
        avg[k] = 10 * std::log10(p / (double)use.size()); spread[k] = std::sqrt(v / (double)use.size());
        const double hz = pointHz((int)k); r.target.push_back(o.bass / (1 + std::pow(hz / 110, 3)) + o.tilt * std::max(0.0, std::log2(hz / 1000)));
    }
    const auto median = [&](auto value) { std::vector<double> v; for (size_t k = 0; k < N; k++) if (pointHz((int)k) > 200 && pointHz((int)k) < 4000) v.push_back(value(k)); std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
    const double shift = median([&](size_t k) { return avg[k] - r.target[k]; });
    for (size_t k = 0; k < N; k++) avg[k] -= shift;
    r.before = avg;
    // where the speaker ends below: the first point, from the middle down, that a third of an octave stays 9 dB under the target
    size_t low = 0; for (size_t k = 100, under = 0; k-- > 0;) { under = avg[k] < r.target[k] - 9 ? under + 1 : 0; if (under == 8) { low = k + 8; break; } }
    r.low = pointHz((int)low);
    for (size_t k = 0; k < N; k++) {
        const double hz = pointHz((int)k); double e = r.target[k] - avg[k];
        if (e > 0) {                                                           // a boost: only what is missing over a wide stretch, and at every spot
            for (size_t j = k > 8 ? k - 8 : 0; j <= std::min(N - 1, k + 8); j++) e = std::min(e, std::max(0.0, r.target[j] - avg[j] + 1.5));
            e = std::min(e, o.most) * std::max(0.0, 1 - spread[k] / 4);
        }
        want[k] = std::max(-12.0, e) * (hz < 300 ? 1 : hz > 3000 ? 0.5 : 1 - 0.5 * std::log(hz / 300) / std::log(10.0));
        double clean = 99; for (const Spot* s : use) clean = std::min(clean, s->clean[k]);
        if (k < low || hz > std::min(16000.0, rate * 0.4) || clean < 6) want[k] = 0, weight[k] = 0.3;
    }
    const auto curve = [&](const Bell& b, std::vector<double>& c) { for (size_t k = 0; k < N; k++) c[k] = bellDb(b, pointHz((int)k), rate); };
    std::vector<std::vector<double>> part; std::vector<double> c(N);
    const auto cost = [&](size_t i, const std::vector<double>& mine) { double s = 0; for (size_t k = 0; k < N; k++) { const double d = want[k] - (have[k] - part[i][k] + mine[k]); s += weight[k] * d * d; } return s; };
    const auto improve = [&](size_t i, double step) {                          // one bell, a little in every direction, kept if it fits better
        double best = cost(i, part[i]);
        for (int way = 0; way < 6; way++) {
            Bell b = r.bells[i]; const double up = way & 1 ? 1 : -1;
            if (way < 2) b.hz *= std::pow(2, up * step / 3); else if (way < 4) b.db += up * step * 2; else b.q *= std::pow(2, up * step);
            b.hz = std::clamp(b.hz, r.low, std::min(16000.0, rate * 0.4)); b.db = std::clamp(b.db, -12.0, o.most); b.q = std::clamp(b.q, 0.5, b.db > 0 ? 2.0 : 8.0);
            curve(b, c); const double now = cost(i, c); if (now >= best) continue;
            best = now; for (size_t k = 0; k < N; k++) have[k] += c[k] - part[i][k];
            part[i] = c; r.bells[i] = b;
        }
    };
    for (int n = 0; n < o.bells; n++) {
        size_t at = 0; double most = 0;                                        // the largest thing left, over a sixth of an octave
        for (size_t k = 2; k + 2 < N; k++) { double e = 0; for (size_t j = k - 2; j <= k + 2; j++) e += want[j] - have[j]; e = std::fabs(e / 5) * weight[k]; if (e > most) most = e, at = k; }
        if (most < 1) break;
        const double e = want[at] - have[at]; size_t a = at, b = at;
        while (a > 0 && (want[a] - have[a]) / e > 0.5) a--;
        while (b + 1 < N && (want[b] - have[b]) / e > 0.5) b++;
        r.bells.push_back({pointHz((int)at), std::clamp(e, -12.0, o.most), std::clamp(1.4 / std::max(0.1, (double)(b - a) / 24), 0.5, e > 0 ? 2.0 : 8.0)});
        part.emplace_back(N); curve(r.bells.back(), part.back()); for (size_t k = 0; k < N; k++) have[k] += part.back()[k];
        for (double step = 0.5; step > 0.03; step *= 0.7) for (size_t i = 0; i < r.bells.size(); i++) improve(i, step);
    }
    r.bells.erase(std::remove_if(r.bells.begin(), r.bells.end(), [](const Bell& b) { return std::fabs(b.db) < 0.5; }), r.bells.end());
    std::sort(r.bells.begin(), r.bells.end(), [](const Bell& a, const Bell& b) { return a.hz < b.hz; });
    double top = 0; r.after = avg;
    for (size_t k = 0; k < N; k++) { double e = 0; for (const Bell& b : r.bells) e += bellDb(b, pointHz((int)k), rate); r.after[k] += e; top = std::max(top, e); }
    r.trim = -top; r.ok = true;                                                // so much quieter before the bells that nothing they lift goes over
    return r;
}

}  // namespace room
}  // namespace al
