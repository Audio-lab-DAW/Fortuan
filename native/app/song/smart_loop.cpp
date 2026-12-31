// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See smart_loop.h.
#include "song/smart_loop.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <complex>

#include "../../dsp/al_fft.h"
#include "../../dsp/al_peaks.h"
#include "song/song.h"

namespace fn::song {
namespace {
constexpr double kStep = 0.25, kEps = 1e-6;  // beats
int bits(uint64_t x) { return (int)std::bitset<64>(x).count(); }
}  // namespace

std::vector<uint8_t> pitchesOf(const std::vector<float>& L, const std::vector<float>& R, double sr, const std::atomic<bool>* stop) {
  constexpr int N = 4096;
  std::vector<uint8_t> out;
  const size_t n = L.size();
  const int by = std::max(1, (int)std::lround(sr / 12000));  // about 12 kHz is enough up to C7, and 3 Hz a bin tells low notes apart
  const double rate = sr / by;
  if (n < (size_t)by || rate < 4000) return out;
  std::vector<float> m(n / by);
  for (size_t i = 0; i < m.size(); ++i) {
    float x = 0;
    for (int k = 0; k < by; ++k) x += R.size() == n ? 0.5f * (L[i * by + k] + R[i * by + k]) : L[i * by + k];
    m[i] = x / by;
  }
  al::dsp::RealFft<float> fft(N);
  std::vector<float> w(N), x(N);
  std::vector<std::complex<float>> X(N / 2 + 1);
  const int len = std::min(N, (int)(rate * 0.2));  // a fifth of a second, the rest is silence
  for (int i = 0; i < len; ++i) w[i] = 0.5f - 0.5f * std::cos(2 * 3.14159265f * (i + 0.5f) / len);
  std::vector<int> cls(N / 2 + 1, -1);
  for (int k = 1; k <= N / 2; ++k) {
    const double f = k * rate / N;
    if (f >= 60 && f <= 2100) cls[k] = ((int)std::lround(12 * std::log2(f / 440) + 69) % 12 + 12) % 12;
  }
  for (double t = 0; t * rate < m.size(); t += kPitchStep) {
    if (stop && *stop) return {};
    const long at = std::lround((t + kPitchStep / 2) * rate) - len / 2;
    std::fill(x.begin(), x.end(), 0.f);
    for (int i = 0; i < len; ++i) if (at + i >= 0 && at + i < (long)m.size()) x[i] = m[at + i] * w[i];
    fft.forward(x.data(), X.data());
    double c[12] = {}, top = 0;
    for (int k = 1; k <= N / 2; ++k) if (cls[k] >= 0) c[cls[k]] += std::norm(X[k]);
    for (double& v : c) { v = std::sqrt(v); top = std::max(top, v); }
    for (double v : c) out.push_back(top > 1e-3 ? (uint8_t)std::lround(255 * v / top) : 0);
  }
  return out;
}

SeamEar::SeamEar(const Song& s, double from, double to) : fTempo(s.tempo), fSigs(s.sigs), fFrom(std::max(0.0, std::floor(from))), fTo(std::max(to, fFrom + 1)) {
  const int n = (int)std::ceil((fTo - fFrom) / kStep);
  const bool solo = s.anySolo();
  for (int ti = 0; ti < (int)s.tracks.size(); ++ti) {
    const Track& t = s.tracks[ti];
    if (!t.sound() || !s.audible(ti, solo)) continue;
    Voice v;
    v.steps.resize((size_t)n);
    v.weight = (float)std::clamp(t.vol, 0.05, 1.0);
    for (const Clip& c : t.clips) {
      if (c.mute || c.start >= fTo || c.start + c.len <= fFrom) continue;
      const double end = c.start + c.len;
      if (c.midi) {
        for (const Note& o : c.notes) {
          const double a = c.start + o.s, b = std::min(end, a + o.l);
          if (a < c.start - kEps || a >= end || b <= fFrom || a >= fTo) continue;
          v.notes = true;
          v.held.push_back({a, b, o.p});
          const int i0 = (int)std::lround((a - fFrom) / kStep), i1 = std::max(i0 + 1, (int)std::lround((b - fFrom) / kStep));
          for (int i = std::max(0, i0); i < std::min(n, i1); ++i) v.steps[i].held[o.p >> 6 & 1] |= 1ull << (o.p & 63);
          if (i0 >= 0 && i0 < n) v.steps[i0].on[o.p >> 6 & 1] |= 1ull << (o.p & 63);
        }
        continue;
      }
      const auto pk = s.peaks.find(c.buf);
      if (pk == s.peaks.end() || c.rev) continue;
      listen(v, pk->second, c.start, end, t.vol * std::pow(10, c.gain / 20), [&](double b) { return s.secondOfBeat(c, b); });
    }
    if (v.notes || v.sound) fVoices.push_back(std::move(v));
  }
}

SeamEar::SeamEar(const Peaks& P, double seconds, double bpm, double lead) : fFrom(0), fTo(std::max(1.0, (seconds - lead) * bpm / 60)) {
  fTempo.set(bpm, false, {});
  Voice v;
  v.steps.resize((size_t)std::ceil((fTo - fFrom) / kStep));
  listen(v, P, 0, fTo, 1, [&](double b) { return lead + b * 60 / bpm; });
  if (v.sound) fVoices.push_back(std::move(v));
}

// a recording that sounds from start to end (beats), secondOf = the second of it at a beat
void SeamEar::listen(Voice& v, const Peaks& P, double start, double end, double gain, const std::function<double(double)>& secondOf) {
  if (!P.levels || P.levels->levels.empty()) return;
  const auto& lv = P.levels->levels[0];
  if (lv.loud.empty() || lv.frames <= 0) return;
  v.sound = true;
  const int n = (int)v.steps.size();
  Piece q{&lv.loud, lv.frames, gain, start, end, kStep, {}};
  const int parts = (int)std::ceil((end - start) / kStep) + 1;
  q.sec.resize((size_t)parts + 1);
  const int j0 = std::max(0, (int)((fFrom - start) / kStep) - 1), j1 = std::min(parts, (int)((fTo - start) / kStep) + 1);
  for (int j = j0; j <= j1; ++j) q.sec[j] = secondOf(start + j * kStep) * P.sr / lv.frames;
  for (int i = std::max(0, (int)std::floor((start - fFrom) / kStep + 0.5)); i < n; ++i) {
    const double b = fFrom + i * kStep;
    if (b >= end - kEps) break;
    const double at = std::max(0.0, (b - start) / kStep);
    const int j = std::min((int)at, parts - 1);
    const double x0 = q.sec[j] + (at - j) * (q.sec[j + 1] - q.sec[j]), x1 = x0 + (q.sec[j + 1] - q.sec[j]);
    const long N = (long)lv.loud.size(), k0 = std::clamp((long)x0, 0L, N), k1 = std::clamp((long)std::ceil(x1), k0, N);
    double sum = 0, hit = 0;
    for (long k = k0; k < k1; ++k) {
      const double l = lv.loud[k] / 32767.0;
      sum += l;
      if (k >= 8) hit = std::max(hit, l - lv.loud[k - 8] / 32767.0);
    }
    Step& S = v.steps[i];
    if (k1 > k0) { S.level += float(std::sqrt(sum / (k1 - k0)) * gain); S.hit = std::max(S.hit, float(std::sqrt(hit) * gain)); }
    const size_t p = (size_t)std::max(0.0, (x0 + x1) / 2 * lv.frames / P.sr / kPitchStep) * 12;
    if (p + 12 <= P.pitches.size()) std::copy_n(&P.pitches[p], 12, S.pitch);
  }
  fPieces.push_back(std::move(q));
}

// how alike the steps from..to (beats) behind a and behind b are, track by track
double SeamEar::same(double a, double b, double from, double to) const {
  const int ia = (int)std::lround((a - fFrom) / kStep), ib = (int)std::lround((b - fFrom) / kStep);
  double got = 0, of = 0;
  auto sounds = [&](const Voice& v) {  // inside the loop
    for (int i = std::max(0, ia); i < std::min(ib, (int)v.steps.size()); ++i) {
      const Step& x = v.steps[i];
      if (x.level > 0.02 || bits(x.on[0] | x.held[0]) + bits(x.on[1] | x.held[1]) > 0) return true;
    }
    return false;
  };
  const bool any = std::any_of(fVoices.begin(), fVoices.end(), sounds);
  for (const Voice& v : fVoices) {
    if (any && !sounds(v)) continue;  // silent before and after the turn, whatever it does outside
    double d = 0, w = 0;
    for (int k = (int)std::lround(from / kStep); k < (int)std::lround(to / kStep); ++k) {
      static const Step none;
      const int i = ia + k, j = ib + k, n = (int)v.steps.size();
      if (i < 0) continue;  // before the song
      const Step &x = i < n ? v.steps[i] : none, &y = j >= 0 && j < n ? v.steps[j] : none;
      for (int h = 0; h < 2; ++h) {
        d += bits(x.on[h] ^ y.on[h]) + 0.5 * bits(x.held[h] ^ y.held[h]);
        w += bits(x.on[h] | y.on[h]) + 0.5 * bits(x.held[h] | y.held[h]);
      }
      const double lo = std::min(x.level, y.level), hi = std::max(x.level, y.level);
      double pitch = 0;
      if (lo > 0.02) {
        double xy = 0, xx = 0, yy = 0;
        for (int c = 0; c < 12; ++c) { xy += x.pitch[c] * y.pitch[c]; xx += x.pitch[c] * x.pitch[c]; yy += y.pitch[c] * y.pitch[c]; }
        if (xx > 0 && yy > 0) pitch = std::min(1.0, 2.5 * (1 - xy / std::sqrt(xx * yy)));
      }
      d += (hi - lo) + std::fabs(x.hit - y.hit) + pitch * lo;
      w += hi + std::max(x.hit, y.hit);
    }
    if (w > 0.05) { got += v.weight * std::max(0.0, 1 - d / w); of += v.weight; }
  }
  return of > 0 ? got / of : 1;
}

double SeamEar::alike(double a, double b) const {
  const double bar = fSigs.at(a).barLen();
  const double after = same(a, b, 0, bar);
  if (a < 0.5) return after;
  // Either one is enough: where the music behind both ends is the same, or the music before them, the turn is a step the song makes itself.
  const double before = same(a, b, -std::min(bar, a), 0);
  return 0.9 * std::max(after, before) + 0.1 * std::min(after, before);
}

double SeamEar::cut(double a, double b) const {
  double lost = 0;
  for (const Voice& v : fVoices) {
    auto over = [&](double x, const Held& h) { return h.s < x - 0.06 && h.e > x + 0.13; };
    for (const Held& h : v.held)
      for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}})
        if (over(x, h) && std::none_of(v.held.begin(), v.held.end(), [&](const Held& o) { return o.p == h.p && over(y, o); })) lost += v.weight;
  }
  return 1 - std::exp(-lost / 3);
}

double SeamEar::levelAt(double beat) const {
  double sum = 0;
  for (const Piece& q : fPieces) {
    if (beat < q.start || beat >= q.end) continue;
    const double at = (beat - q.start) / q.step;
    const size_t j = (size_t)at;
    if (j + 1 >= q.sec.size()) continue;
    const double x = q.sec[j] + (at - j) * (q.sec[j + 1] - q.sec[j]);
    if (x < 0 || x >= q.loud->size()) continue;
    const double l = (*q.loud)[(size_t)x] / 32767.0 * q.gain;
    sum += l * l;
  }
  return std::sqrt(sum);
}

double SeamEar::lead(double at, double most) const {
  double early = 0;
  for (const Voice& v : fVoices)
    for (const Held& h : v.held) if (h.s < at - 1e-4 && h.s >= at - most) early = std::max(early, at - h.s);
  // in recordings: the level climbs steeply before the line. `loud` looks 15 ms ahead, so a hit exactly on the line climbs that early
  const double ms = fTempo.bpmAt(at) / 60000, look = 15 * ms, grain = 1.5 * ms;
  const double peak = [&] { double p = 0; for (double t = at - most; t < at + 40 * ms; t += grain) p = std::max(p, levelAt(t)); return p; }();
  const double low = levelAt(at - most - look - 5 * ms);
  if (peak > 0.02 && peak > 2.5 * low)
    for (double t = at - most - look; t < at - look - 2 * ms; t += grain)
      if (levelAt(t) > low + 0.3 * (peak - low)) { early = std::max(early, at - (t + look)); break; }
  return early;
}

void SeamEar::polish(double& a, double& b) const {
  const double ms = fTempo.bpmAt(a) / 60000, bar = fSigs.at(a).barLen();
  bool notes = false;
  for (const Voice& v : fVoices)
    for (const Held& h : v.held) notes |= (h.e > a - 1 && h.s < a + bar) || (h.e > b - 1 && h.s < b + bar);
  if (!notes && !fPieces.empty() && b - a > 1.5) {
    // only recordings: the beat is theirs. If they run a little beside the grid, the end moves to where the start comes again
    const double grain = 4 * ms, most = 0.24;
    const int n = std::min(2000, (int)((bar + 0.5) / grain)), m = (int)(most / grain);
    std::vector<double> x((size_t)n), y((size_t)(n + 2 * m));
    auto climb = [&](double t) { return std::max(0.0, levelAt(t) - levelAt(t - 10 * ms)); };
    for (int i = 0; i < n; ++i) x[i] = climb(a - 0.25 + i * grain);
    for (int i = 0; i < n + 2 * m; ++i) y[i] = climb(b - 0.25 + (i - m) * grain);
    double at0 = 0, best = 0;
    int by = 0;
    for (int d = 0; d <= 2 * m; ++d) {
      double xy = 0, xx = 0, yy = 0;
      for (int i = 0; i < n; ++i) { xy += x[i] * y[i + d]; xx += x[i] * x[i]; yy += y[i + d] * y[i + d]; }
      const double r = xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0;
      if (d == m) at0 = r;
      if (r > best) { best = r; by = d - m; }
    }
    if (best > 0.6 && best > at0 + 0.1 && std::abs(by) > 1) b += by * grain;
  }
  // a hit that begins just before the line belongs to the bar behind it: both ends move in front of it, the length stays
  const double early = std::max(lead(a, 40 * ms), lead(b, 40 * ms));
  if (early > 1 * ms && a - early - 3 * ms >= 0) { a -= early + 3 * ms; b -= early + 3 * ms; }
}

namespace {
struct Part { double a, b; };  // a part of the song, or what is skipped
std::vector<SmartLoop> choose(const SeamEar& ear, const SmartLoopAsk& q, double last, Part skip, const std::vector<Part>& parts) {
  const SigMap& G = ear.sigs();
  std::vector<SmartLoop> out;
  const double beat = std::max(0.0, q.beat);
  const SigMap::Pos here = G.pos(beat);
  const double unit = here.sig ? 4.0 / here.sig->d : 1;
  std::vector<int> lens = q.bars > 0 ? std::vector<int>{q.bars} : std::vector<int>{4, 8, 2, 1};
  const double room = !q.playing ? 1e-3 : q.wait ? unit : 0.25 * unit;  // the engine must hear of the end in time

  auto rate = [&](double a, double b, int bars, bool whole) {
    if (b < beat + room || (skip.b > skip.a && a < skip.b && b > skip.a)) return;
    SmartLoop L{a, b, bars, ear.alike(a, b), 0};
    double x = L.seam - 0.3 * ear.cut(a, b);
    if (q.bars <= 0) x -= SeamEar::lengthCost(bars);
    if (b > last + kEps && beat < last) x -= 0.5;  // it would go round through the silence behind the song
    double phrase = 0;  // where phrases are counted from: the song's part, else the song
    for (const Part& c : parts) {
      if (beat >= c.a - kEps && beat < c.b) phrase = c.a;
      for (double line : {c.a, c.b}) if (line > a + kEps && line < b - kEps) x -= 0.12;  // two parts of the song in one loop
      if (std::fabs(c.a - a) < kEps) x += 0.03;
      if (std::fabs(c.b - b) < kEps) x += 0.03;
    }
    if (whole) {
      const double from = G.barsIn(phrase, a);
      const int k = (int)std::lround(std::fabs(from));
      if (k % bars == 0) x += 0.10; else if (bars > 2 && k % 2 == 0) x += 0.03;
    }
    x -= a > beat ? 0.08 * (a - beat) / unit + 0.02 : 0.10 * (beat - a) / (b - a);  // near the playhead, with time left before it turns back
    L.score = x;
    out.push_back(L);
  };
  for (int n : lens) {
    if (!q.wait) {  // from the beat under the playhead, the same place n bars on
      const double under = std::floor(here.in / unit + kEps) * unit;
      double in = under;
      int bar = here.bar;
      if (q.playing) {  // up to the next beat, or the one after it when that is too near
        in += unit;
        if (here.start + in < beat + room) in += unit;
        while (in > here.len - kEps && in > 0) { in -= here.len; ++bar; }
        in = std::max(0.0, in);
        bar -= n;
        if (bar < 0) { bar = here.bar; in = under; }  // not that much was heard yet
      }
      rate(G.barStart(bar) + in, G.barStart(bar + n) + in, n, false);
      continue;
    }
    for (int k = std::max(0, here.bar - n + 1); k <= here.bar + (q.playing ? 1 : 0); ++k) rate(G.barStart(k), G.barStart(k + n), n, true);
  }
  std::stable_sort(out.begin(), out.end(), [](const SmartLoop& x, const SmartLoop& y) { return x.score > y.score; });
  for (SmartLoop& L : out) {
    double a = L.a, b = L.b;
    ear.polish(a, b);
    if (b > beat + 1e-3) { L.a = a; L.b = b; }
  }
  return out;
}
}  // namespace

std::vector<SmartLoop> smartLoops(const Song& s, const SmartLoopAsk& q) {
  const int bar = s.sigs.pos(std::max(0.0, q.beat)).bar, most = q.bars > 0 ? q.bars : 8;
  double last = 0;  // where the music ends
  for (const Track& t : s.tracks) for (const Clip& c : t.clips) if (!c.mute) last = std::max(last, c.start + c.len);
  std::vector<Part> parts;
  for (const Section& c : s.sections) if (!c.side) parts.push_back({c.start, c.start + c.len});
  return choose(SeamEar(s, s.sigs.barStart(std::max(0, bar - most - 1)), s.sigs.barStart(bar + most + 3)), q, last, {s.skipA, s.skipB}, parts);
}

std::vector<SmartLoop> smartLoops(const std::vector<float>& L, const std::vector<float>& R, double sr, double bpm, double lead, const SmartLoopAsk& q) {
  if (L.empty() || sr <= 0 || bpm <= 0) return {};
  Peaks P;
  peaksFrom(L, R, sr, P);
  P.pitches = pitchesOf(L, R, sr);
  const double secs = L.size() / sr;
  return choose(SeamEar(P, secs, bpm, lead), q, (secs - lead) * bpm / 60, {0, 0}, {});
}

}  // namespace fn::song
