// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see lineup.h.
#include "timing/lineup.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fn::timing {
namespace {

constexpr float kFloor = 45;     // dB under the loudest: quieter is silence
constexpr float kTurn = 0.9f;     // how much the tone turns between two syllables
constexpr double kPart = 0.45;   // a sound without gaps gets a point on a clear rise at most this often (seconds)

float loudest(const Frames& f) {
  std::vector<float> l = f.level;
  if (l.empty()) return -100;
  const size_t k = l.size() * 98 / 100;
  std::nth_element(l.begin(), l.begin() + (long)k, l.end());
  return l[k];
}

// how much of a frame is hiss, 0 to about 1.6: the air against the rest, and only where there is something to hear
float airOf(const Frames& f, int i, float top) {
  const float a = f.air[(size_t)i], open = std::clamp((a - (top - 42)) / 14, 0.f, 1.f);
  return 1.6f * open * std::clamp((a - f.level[(size_t)i] + 16) / 14, 0.f, 1.f);
}

// what is compared: the level, how it rises, and the tone (each band against the frame and against its own usual share)
struct Look {
  static constexpr int kDims = Frames::kBands + 3;
  int n = 0;
  std::vector<float> v;
  const float* at(int i) const { return v.data() + (size_t)i * kDims; }
};
Look lookOf(const Frames& f) {
  Look o;
  o.n = f.n();
  o.v.assign((size_t)o.n * Look::kDims, 0.f);
  const float top = loudest(f), bottom = top - kFloor;
  std::vector<float> lev((size_t)o.n);
  for (int i = 0; i < o.n; ++i) lev[(size_t)i] = std::clamp((f.level[(size_t)i] - bottom) / kFloor, 0.f, 1.2f);
  std::vector<double> mean(Frames::kBands, 0), dev(Frames::kBands, 0);
  double w = 1e-9;
  auto share = [&](int i, int b) { return std::max(f.at(i)[b], bottom - 15) - std::max(f.level[(size_t)i], bottom); };
  for (int i = 0; i < o.n; ++i) if (lev[(size_t)i] > 0.2f) { w += 1; for (int b = 0; b < Frames::kBands; ++b) mean[(size_t)b] += share(i, b); }
  for (double& m : mean) m /= w;
  for (int i = 0; i < o.n; ++i) if (lev[(size_t)i] > 0.2f) for (int b = 0; b < Frames::kBands; ++b) { const double d = share(i, b) - mean[(size_t)b]; dev[(size_t)b] += d * d; }
  for (double& d : dev) d = std::sqrt(d / w) + 3;
  const int back = std::max(1, (int)std::lround(0.02 / f.hop));
  for (int i = 0; i < o.n; ++i) {
    float* q = &o.v[(size_t)i * Look::kDims];
    q[0] = 2.2f * lev[(size_t)i];
    q[1] = 3.0f * std::clamp(lev[(size_t)std::min(o.n - 1, i + back)] - lev[(size_t)std::max(0, i - back)], -0.2f, 0.6f);
    q[2] = f.air.empty() ? 0.f : airOf(f, i, top);
    const float s = 0.24f * std::min(1.f, lev[(size_t)i] * 2.5f);  // the tone of silence says nothing
    for (int b = 0; b < Frames::kBands; ++b) q[3 + b] = s * (float)std::clamp((share(i, b) - mean[(size_t)b]) / dev[(size_t)b], -2.5, 2.5);
  }
  return o;
}

// an S, SH, F or the burst of a T, K, P: where its air starts and ends
struct Air { int a, z; bool hit; };
std::vector<Air> airIn(const Frames& f) {
  std::vector<Air> r;
  if (f.air.empty()) return r;
  const float top = loudest(f);
  const int n = f.n(), apart = std::max(2, (int)std::lround(0.06 / f.hop));
  std::vector<float> x((size_t)n);
  for (int i = 0; i < n; ++i) x[(size_t)i] = airOf(f, i, top);
  for (int i = 0; i < n; ++i) {
    if (x[(size_t)i] < 0.7f) continue;
    int z = i, best = i;
    while (z < n && x[(size_t)z] >= 0.35f) { if (f.air[(size_t)z] > f.air[(size_t)best]) best = z; ++z; }
    // its start: where the air has come up to 8 dB under its loudest
    int a = best, e = best;
    while (a > 0 && a > best - 60 && f.air[(size_t)a - 1] > f.air[(size_t)best] - 8) --a;
    while (e + 1 < n && f.air[(size_t)e + 1] > f.air[(size_t)best] - 8) ++e;
    if (r.empty() || a - r.back().a >= apart) r.push_back({a, e + 1, (e + 1 - a) * f.hop < 0.045});
    i = std::max(z, e + 1);
  }
  return r;
}

// where the tone turns inside a word: from one vowel to the next, into an L, N, M or R
std::vector<std::pair<int, float>> turnsIn(const Look& L, const Frames& f) {
  const int n = L.n, w = std::max(2, (int)std::lround(0.03 / f.hop)), apart = std::max(2, (int)std::lround(0.09 / f.hop));
  std::vector<float> d((size_t)n, 0.f);
  for (int i = 2 * w; i + 2 * w < n; ++i) {
    float s = 0;
    for (int k = 0; k < Look::kDims; ++k) {
      if (k == 1) continue;  // the rise is the level once more
      float a = 0, z = 0;
      for (int j = 1; j <= w; ++j) { a += L.at(i - j)[k]; z += L.at(i + j)[k]; }
      s += (a - z) * (a - z);
    }
    d[(size_t)i] = std::sqrt(s) / (float)w;
  }
  std::vector<std::pair<int, float>> r;
  for (int i = 1; i + 1 < n; ++i) {
    if (d[(size_t)i] < kTurn) continue;
    bool peak = true;
    for (int j = std::max(0, i - apart); peak && j <= std::min(n - 1, i + apart); ++j) peak = d[(size_t)j] < d[(size_t)i] || (d[(size_t)j] == d[(size_t)i] && j >= i);
    if (peak) r.push_back({i, d[(size_t)i]});
  }
  return r;
}

// where the melody goes on to another note without a gap, and how far (semitones)
std::vector<std::pair<int, float>> stepsIn(const Frames& f) {
  std::vector<std::pair<int, float>> r;
  const int n = (int)f.pitch.size(), w = std::max(3, (int)std::lround(0.1 / f.hop)), apart = std::max(2, (int)std::lround(0.12 / f.hop));
  std::vector<float> d((size_t)n, 0.f);
  auto level = [&](int a, int z) {  // the usual note of these frames, 0 = hardly any
    std::vector<float> p;
    for (int i = std::max(0, a); i < std::min(n, z); ++i) if (f.pitch[(size_t)i] > 0) p.push_back(f.pitch[(size_t)i]);
    if ((int)p.size() < w / 2) return 0.f;
    std::nth_element(p.begin(), p.begin() + (long)p.size() / 2, p.end());
    return p[p.size() / 2];
  };
  for (int i = w; i + w < n; ++i) if (const float a = level(i - w, i), z = level(i, i + w); a > 0 && z > 0 && std::fabs(z - a) < 13) d[(size_t)i] = z - a;
  for (int i = 1; i + 1 < n; ++i) {
    const float v = std::fabs(d[(size_t)i]);
    if (v < 0.8f) continue;
    int e = i;
    bool peak = true;
    for (int j = std::max(0, i - apart); peak && j <= std::min(n - 1, i + apart); ++j) peak = std::fabs(d[(size_t)j]) < v || (std::fabs(d[(size_t)j]) == v && j >= i);
    if (!peak) continue;
    while (e + 1 < n && std::fabs(d[(size_t)e + 1]) == v) ++e;
    // the moment it passes the middle between both notes
    const float a = level(i - w, i), z = level(e, e + w), half = (a + z) / 2, up = z > a ? 1.f : -1.f;
    int at = (i + e) / 2, best = n;
    for (int q = std::max(1, i - w); q < std::min(n, e + w); ++q) {
      if (f.pitch[(size_t)q] <= 0 || (f.pitch[(size_t)q] - half) * up < 0) continue;
      int b = q - 1;
      while (b > 0 && b > q - w && f.pitch[(size_t)b] <= 0) --b;
      if (f.pitch[(size_t)b] <= 0 || (f.pitch[(size_t)b] - half) * up >= 0) continue;
      if (const int dist2 = std::abs(q - (i + e) / 2); dist2 < best) { best = dist2; at = q; }
    }
    r.push_back({at, d[(size_t)i]});
  }
  return r;
}

}  // namespace

std::vector<std::pair<int, int>> wordsIn(const Frames& f) {
  std::vector<std::pair<int, int>> w;
  const float top = loudest(f), on = top - 30, off = top - 36;
  if (top < -75) return w;
  bool in = false;
  int a = 0;
  for (int i = 0; i <= f.n(); ++i) {
    const float l = i < f.n() ? f.level[(size_t)i] : -200;
    if (!in && l > on) { in = true; a = i; while (a > 0 && f.level[(size_t)a - 1] > off && f.level[(size_t)a - 1] < f.level[(size_t)a]) --a; }
    else if (in && l < off) { in = false; w.push_back({a, i}); }
  }
  // a breath inside a word parts nothing; a click is no word
  const int gap = (int)std::lround(0.07 / f.hop), least = (int)std::lround(0.05 / f.hop);
  std::vector<std::pair<int, int>> r;
  for (auto& k : w) if (!r.empty() && k.first - r.back().second < gap) r.back().second = k.second; else r.push_back(k);
  r.erase(std::remove_if(r.begin(), r.end(), [&](auto& k) { return k.second - k.first < least; }), r.end());
  return r;
}

std::vector<Spot> spotsIn(const Frames& f) {
  std::vector<Spot> all, r;
  if (f.n() < 20) return r;
  for (const Air& s : airIn(f)) all.push_back({s.a, s.hit ? s.a : s.z, s.hit ? Pull::Hit : Pull::Hiss});
  const auto words = wordsIn(f);
  for (auto& [a, z] : words) all.push_back({a, a, Pull::Word});
  for (auto& [i, much] : turnsIn(lookOf(f), f)) all.push_back({i, i, Pull::Syllable});
  for (auto& [i, much] : stepsIn(f)) all.push_back({i, i, Pull::Note});
  for (auto& [a, z] : words) all.push_back({z, z, Pull::End});
  const int gap = std::max(1, (int)std::lround(0.05 / f.hop));  // what comes first in `all` counts more
  for (const Spot& s : all) if (std::none_of(r.begin(), r.end(), [&](const Spot& q) { return s.a < q.z + gap && s.z > q.a - gap; })) r.push_back(s);
  std::sort(r.begin(), r.end(), [](const Spot& a, const Spot& b) { return a.a < b.a; });
  return r;
}

std::vector<Pull> lineUp(const Frames& lead, const Frames& second, double reach) {
  std::vector<Pull> out;
  const int n = second.n(), m = lead.n();
  if (n < 4 || m < 4) return out;
  const auto words = wordsIn(second), leads = wordsIn(lead);
  if (words.empty() || leads.empty()) return out;
  const Look A = lookOf(lead), B = lookOf(second);
  const int R = std::max(1, (int)std::lround(reach / second.hop)), W = 2 * R + 1;
  // the cheapest way through both: for every frame j of the second one, frame j + k - R of the lead
  const float kBig = 1e18f, kStep = 0.12f;
  std::vector<float> prev((size_t)W, kBig), cur((size_t)W, kBig);
  std::vector<uint8_t> way((size_t)n * (size_t)W, 0);  // 0 both go on, 1 the second alone, 2 the lead alone
  std::vector<float> dist((size_t)n, 0.f);
  std::vector<double> shift((size_t)n, 0);  // frames the lead is later
  double apart = 0;       // the interval between the two, semitones
  bool sung = false;      // known: the notes count too
  auto cost = [&](int j, int i) {
    if (i < 0 || i >= m) return 3.f;
    const float *a = A.at(i), *b = B.at(j);
    float s = 0;
    for (int d = 0; d < Look::kDims; ++d) { const float q = a[d] - b[d]; s += q * q; }
    if (sung && lead.pitch[(size_t)i] > 0 && second.pitch[(size_t)j] > 0) {
      const float q = std::min(2.f, std::fabs(second.pitch[(size_t)j] - lead.pitch[(size_t)i] - (float)apart));
      s += 0.35f * q * q;
    }
    return std::sqrt(s);
  };
  auto walk = [&] {
    for (int j = 0; j < n; ++j) {
      for (int k = 0; k < W; ++k) {
        const float c = cost(j, j + k - R);
        float best = j ? prev[(size_t)k] : 0.004f * (float)std::abs(k - R);
        uint8_t w = 0;
        if (j && k + 1 < W && prev[(size_t)k + 1] + kStep < best) { best = prev[(size_t)k + 1] + kStep; w = 1; }  // the lead stood still
        if (k && cur[(size_t)k - 1] + kStep + 0.5f * c < best + c) { cur[(size_t)k] = cur[(size_t)k - 1] + kStep + 0.5f * c; way[(size_t)j * (size_t)W + (size_t)k] = 2; continue; }
        cur[(size_t)k] = best + c;
        way[(size_t)j * (size_t)W + (size_t)k] = w;
      }
      std::swap(prev, cur);
    }
    int k = (int)(std::min_element(prev.begin(), prev.end()) - prev.begin());
    for (int j = n - 1; j >= 0; --j) {
      double sum = 0;
      int c = 0;
      for (;;) {
        sum += k - R;
        ++c;
        if (way[(size_t)j * (size_t)W + (size_t)k] != 2) break;
        --k;
      }
      shift[(size_t)j] = sum / c;
      dist[(size_t)j] = cost(j, j + (int)std::lround(shift[(size_t)j]));
      if (way[(size_t)j * (size_t)W + (size_t)k] == 1) ++k;
    }
  };
  walk();
  // the same melody, or one a third above: where most notes lie the same distance apart, the notes say where they change
  if (!lead.pitch.empty() && !second.pitch.empty()) {
    std::vector<double> d;
    for (int j = 0; j < n; ++j) {
      const int i = j + (int)std::lround(shift[(size_t)j]);
      if (i >= 0 && i < m && lead.pitch[(size_t)i] > 0 && second.pitch[(size_t)j] > 0) d.push_back(second.pitch[(size_t)j] - lead.pitch[(size_t)i]);
    }
    if (d.size() > 40) {
      std::nth_element(d.begin(), d.begin() + (long)d.size() / 2, d.end());
      apart = d[d.size() / 2];
      sung = std::count_if(d.begin(), d.end(), [&](double x) { return std::fabs(x - apart) < 1.2; }) > (long)d.size() / 2;
      if (sung) walk();
    }
  }
  auto middle = [&](int a, int z) {  // the usual shift of these frames
    a = std::clamp(a, 0, n - 1);
    z = std::clamp(z, a + 1, n);
    std::vector<double> s(shift.begin() + a, shift.begin() + z);
    std::nth_element(s.begin(), s.begin() + (long)s.size() / 2, s.end());
    return s[s.size() / 2];
  };
  const int few = std::max(2, (int)std::lround(0.05 / second.hop)), close = (int)std::lround(0.09 / second.hop);
  // an edge of the lead's own words near the place it should be at says it to the frame
  auto edge = [&](double at, bool start) {
    double best = at, d = close;
    for (auto& w : leads) { const double e = start ? w.first : w.second, q = std::fabs(e - at); if (q < d) { d = q; best = e; } }
    return best;
  };
  auto sounds = [&](double i) {
    for (auto& w : leads) if (i >= w.first - close && i <= w.second + close) return true;
    return false;
  };
  const Frames& f = second;
  auto rise = [&](const Frames& x, int i) { const int b = std::max(1, (int)std::lround(0.015 / x.hop)); return i - b < 0 || i + b >= x.n() ? 0.f : x.level[(size_t)(i + b)] - x.level[(size_t)(i - b)]; };
  // how unlike the two are around a place, against what is usual in this recording
  std::vector<float> usual;
  for (auto& [a, z] : words) usual.insert(usual.end(), dist.begin() + a, dist.begin() + std::min(z, n));
  std::nth_element(usual.begin(), usual.begin() + (long)usual.size() / 2, usual.end());
  const float mid = std::max(0.35f, usual[usual.size() / 2]);
  auto alike = [&](int i) {
    double s = 0;
    int c = 0;
    for (int q = std::max(0, i - few); q <= std::min(n - 1, i + few); ++q, ++c) s += dist[(size_t)q];
    return s / std::max(1, c) < mid * 2.2;
  };
  auto put = [&](double from, double to, bool start, Pull::Kind k, bool sure) { out.push_back({from * f.hop, to * f.hop, start, k, sure && alike((int)from)}); };
  const auto air2 = airIn(second), air1 = airIn(lead);
  const auto turn2 = turnsIn(B, second), turn1 = turnsIn(A, lead);
  // S and T first: they are what is heard twice. Each goes onto the lead's own one, start on start
  std::vector<char> taken(air1.size(), 0);
  for (const Air& s : air2) {
    const double t = s.a + middle(s.a - few / 2, s.a + few);
    int best = -1;
    double d = close;
    for (size_t q = 0; q < air1.size(); ++q) if (const double e = std::fabs(air1[q].a - t); !taken[q] && e < d) { d = e; best = (int)q; }
    if (best < 0) { if (sounds(t)) put(s.a, t, true, s.hit ? Pull::Hit : Pull::Hiss, false); continue; }
    taken[(size_t)best] = 1;
    const Air& l = air1[(size_t)best];
    put(s.a, l.a, true, s.hit ? Pull::Hit : Pull::Hiss, d * f.hop < 0.05);
    if (!s.hit && !l.hit) put(s.z, l.z, true, Pull::Syllable, true);  // where the vowel after it starts
  }
  for (auto& [a, z] : words) {
    const double sa = a + middle(a, a + few), sz = z + middle(z - few, z);
    if (sounds(sa)) { const double e = edge(sa, true); put(a, e, true, Pull::Word, std::fabs(e - sa) * f.hop < 0.06); }
    // a long sound without a gap: points on its clear rises
    const int part = (int)std::lround(kPart / f.hop);
    for (int i = a + part, last = a; i < z - part / 2; ++i) {
      if (i - last < part || rise(f, i) < 7 || rise(f, i) < rise(f, i - 1) || rise(f, i) < rise(f, i + 1)) continue;
      const double t = i + middle(i - few / 2, i + few);
      int hit = (int)std::lround(t);
      float up = 0;
      for (int q = hit - close / 3; q <= hit + close / 3; ++q) if (const float r = rise(lead, q); r > up) { up = r; hit = q; }
      if (up < 5) continue;
      put(i, hit, true, Pull::Syllable, true);
      last = i;
    }
    if (sounds(sz)) put(z, edge(sz, false), false, Pull::End, true);
  }
  // syllables: the tone turns at the same moment of the song in both
  for (const auto& [i, much] : turn2) {
    const double t = i + middle(i - few / 2, i + few);
    double d = close * 0.6;
    int best = -1;
    for (const auto& [l, m2] : turn1) if (const double e = std::fabs(l - t); e < d && m2 > much * 0.5f && m2 < much * 2) { d = e; best = l; }
    if (best >= 0) put(i, best, true, Pull::Syllable, true);
  }
  // notes: where the melody goes on in both. A slide is no sharp place: only where nothing better is close (rank below)
  if (sung) {
    const auto step1 = stepsIn(lead);
    for (const auto& [i, much] : stepsIn(second)) {
      const double t = i + middle(i - few / 2, i + few);
      double d = close * 1.5;
      int best = -1;
      for (const auto& [l, m2] : step1) if (const double e = std::fabs(l - t); e < d && m2 * much > 0 && std::fabs(m2 - much) < 1.5) { d = e; best = l; }
      if (best >= 0) { put(i, best, true, Pull::Syllable, true); out.back().kind = Pull::Note; }
    }
  }
  // two at one place: S and T count most, then where a word starts, then a syllable, then an end. What crosses another goes
  auto rank = [](const Pull& p) { return p.kind == Pull::Hiss || p.kind == Pull::Hit ? (p.sure ? 4 : 1) : p.kind == Pull::Word ? 3 : p.kind == Pull::Syllable ? 2 : p.kind == Pull::Note ? 0 : 1; };
  std::stable_sort(out.begin(), out.end(), [&](const Pull& a, const Pull& b) { return rank(a) > rank(b); });
  std::vector<Pull> r;
  for (const Pull& p : out) {
    if (std::fabs(p.to - p.from) > reach + 0.1) continue;
    const auto at = std::lower_bound(r.begin(), r.end(), p, [](const Pull& a, const Pull& b) { return a.from < b.from; });
    // nothing squeezed or pulled beyond what still sounds right; between two words there is nothing to hear
    auto fits = [&](const Pull& a, const Pull& b) {
      const double was = b.from - a.from, now = b.to - a.to;
      if (was < (b.kind == Pull::Syllable && a.kind == Pull::Hiss ? 0.03 : 0.045)) return false;
      const bool gap = a.kind == Pull::End && b.kind != Pull::End;
      return gap ? now > 0.01 : now > was * 0.5 - 0.005 && now < was * 2 + 0.01;
    };
    if ((at != r.begin() && !fits(*(at - 1), p)) || (at != r.end() && !fits(p, *at))) continue;
    // a slide from note to note is no sharp place: it counts only where the ones around it are clearly wrong
    if (p.kind == Pull::Note && at != r.begin() && at != r.end()) {
      const Pull &a = *(at - 1), &b = *at;
      if (std::fabs(a.to + (b.to - a.to) * (p.from - a.from) / (b.from - a.from) - p.to) < 0.045) continue;
    }
    r.insert(at, p);
  }
  return r;
}

double alike(const Frames& lead, const Frames& second, const std::vector<Pull>& pulls) {
  const int n = second.n(), m = lead.n();
  if (pulls.size() < 2 || !n || !m) return 0;
  // where both sing or one of them does, the loudness of every band against its own average: words and vowels, not the voice's colour
  float top1 = -120, top2 = -120;
  for (float v : lead.level) top1 = std::max(top1, v);
  for (float v : second.level) top2 = std::max(top2, v);
  struct Pair { float a[Frames::kBands], b[Frames::kBands]; };
  std::vector<Pair> P;
  size_t k = 1;
  for (int i = 0; i < n; i += 2) {
    const double t = i * second.hop;
    if (t < pulls.front().from || t > pulls.back().from) continue;
    while (k + 1 < pulls.size() && pulls[k].from < t) ++k;
    const Pull &u = pulls[k - 1], &w = pulls[k];
    const int j = (int)std::lround((u.to + (w.to - u.to) * (t - u.from) / std::max(1e-6, w.from - u.from)) / lead.hop);
    if (j < 0 || j >= m || (lead.level[(size_t)j] < top1 - 35 && second.level[(size_t)i] < top2 - 35)) continue;
    Pair q;
    for (int b = 0; b < Frames::kBands; ++b) { q.a[b] = std::max(lead.at(j)[b] - top1, -60.f); q.b[b] = std::max(second.at(i)[b] - top2, -60.f); }
    P.push_back(q);
  }
  if (P.size() < 50) return 0;
  double ab = 0, aa = 0, bb = 0;
  for (int b = 0; b < Frames::kBands; ++b) {
    double ma = 0, mb = 0;
    for (const Pair& q : P) { ma += q.a[b]; mb += q.b[b]; }
    ma /= (double)P.size();
    mb /= (double)P.size();
    for (const Pair& q : P) { ab += (q.a[b] - ma) * (q.b[b] - mb); aa += (q.a[b] - ma) * (q.a[b] - ma); bb += (q.b[b] - mb) * (q.b[b] - mb); }
  }
  return aa > 0 && bb > 0 ? std::max(0.0, ab / std::sqrt(aa * bb)) : 0;
}

}  // namespace fn::timing
