// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "rebuild/rebuild.h"

#include <algorithm>
#include <cmath>

namespace fn::rebuild {
namespace {
constexpr float kGrid = 8388608.f;  // 2^23
constexpr float kTop = 8388607.f / kGrid;

float grid(float v) { return std::clamp(std::nearbyint(v * kGrid), -kGrid, kGrid - 1) / kGrid; }

// mean square of [a, b) over both channels
double power(const ai::Audio& a, size_t from, size_t to) {
  to = std::min(to, a.frames());
  if (from >= to) return 0;
  double s = 0;
  for (auto& c : a.ch)
    for (size_t i = from; i < to; ++i) s += (double)c[i] * c[i];
  return s / (double)((to - from) * a.ch.size());
}
double db(double p) { return 10 * std::log10(p + 1e-12); }
std::vector<float> lowPassed(const std::vector<float>& x, double sr) {
  std::vector<float> y(x.size());
  const float k = (float)(1 - std::exp(-2 * ai::kPi * 150 / sr));
  float a = 0, b = 0;
  for (size_t i = 0; i < x.size(); ++i) { a += k * (x[i] - a); b += k * (a - b); y[i] = b; }
  return y;
}
}  // namespace

void toGrid(ai::Audio& a) {
  for (auto& c : a.ch)
    for (float& v : c) v = grid(v);
}

Part restOf(const ai::Audio& song, std::vector<Part>& parts) {
  const size_t n = song.frames();
  for (auto& p : parts) {
    p.audio = ai::stereo(p.audio);
    for (auto& c : p.audio.ch) c.resize(n, 0.f);
    p.audio.sr = song.sr;
    toGrid(p.audio);
  }
  ai::Audio want = ai::stereo(song);
  toGrid(want);
  Part r{"rest", "Rest", 0xff8a93a6, want};  // colour: a track colour, the same in every theme
  for (size_t c = 0; c < 2; ++c)
    for (size_t i = 0; i < n; ++i) {
      float left = want.ch[c][i];
      for (auto& p : parts) left -= p.audio.ch[c][i];  // exact: all on one grid and far under 2^24 steps
      // a rest beyond full scale cannot be kept: the parts give the excess back, one after the other
      if (left > kTop || left < -1.f) {
        float over = left > kTop ? left - kTop : left + 1.f;
        for (auto& p : parts) {
          float& v = p.audio.ch[c][i];
          const float to = std::clamp(v + over, -1.f, kTop);
          over -= to - v;
          v = to;
          if (over == 0) break;
        }
        left = left > kTop ? kTop : -1.f;
      }
      r.audio.ch[c][i] = left;
    }
  return r;
}

size_t differences(const ai::Audio& song, const std::vector<Part>& parts, size_t pad) {
  ai::Audio want = ai::stereo(song);
  toGrid(want);
  size_t bad = 0;
  for (size_t c = 0; c < 2; ++c)
    for (size_t i = 0; i < want.frames(); ++i) {
      float s = 0;
      for (auto& p : parts)
        if (i + pad < p.audio.frames()) s += p.audio.ch[std::min(c, p.audio.ch.size() - 1)][i + pad];
      if (s != want.ch[c][i]) ++bad;
    }
  return bad;
}

void findGrid(const std::vector<float>& beat, double sr, double& bpm, double& downbeat) {
  bpm = rest::guessBpm(beat, sr);
  downbeat = 0;
  if (bpm <= 0) { bpm = 120; return; }
  const double P = 60 / bpm, phase = rest::beatPhase(beat, sr, bpm);
  // which of the four beats is the one: the low end changes most from bar to bar (and starts) on the downbeat
  const std::vector<float> low = lowPassed(beat, sr);
  double best = -1;
  int pick = 0;
  for (int k = 0; k < 4; ++k) {
    double score = 0, was = 0;
    for (double t = phase + k * P; (t + 4 * P) * sr <= (double)low.size(); t += 4 * P) {
      double s = 0;
      const size_t a = (size_t)(t * sr), b = (size_t)((t + 4 * P) * sr);
      for (size_t i = a; i < b; i += 4) s += (double)low[i] * low[i];
      const double v = std::sqrt(s / (double)((b - a) / 4 + 1));
      score += std::fabs(v - was);
      was = v;
    }
    if (score > best * 1.02) { best = score; pick = k; }  // as good: the earlier beat
  }
  downbeat = phase + pick * P;
  // the beat is heard in 10 ms steps: a beat that far before the start is the start
  const double bar = 4 * P;
  if (downbeat > bar - .03) downbeat -= bar;
  if (std::fabs(downbeat) < .03) downbeat = 0;
}

std::vector<Section> findSections(const std::vector<Part>& parts, double sr, double bpm, size_t frames, int lead) {
  const double perBar = 240 / bpm * sr;
  const int bars = (int)std::ceil((double)frames / perBar - .02);
  std::vector<Section> out;
  if (bars <= 0 || parts.empty()) return out;
  std::vector<std::vector<double>> lev((size_t)bars);
  std::vector<double> all((size_t)bars);
  const Part* drums = nullptr;
  for (auto& p : parts)
    if (p.key == "drums") drums = &p;
  for (int b = 0; b < bars; ++b) {
    double sum = 0;
    for (auto& p : parts) {
      const double e = power(p.audio, (size_t)(b * perBar), (size_t)((b + 1) * perBar));
      lev[(size_t)b].push_back(std::max(-60.0, db(e)));
      sum += e;
    }
    all[(size_t)b] = db(sum);
  }
  // a change: the parts differ clearly between the four bars before and the four after; boundaries stand on fours
  auto mean = [&](int from, int to, size_t p) {
    double s = 0;
    int n = 0;
    for (int b = std::max(0, from); b < std::min(bars, to); ++b, ++n) s += lev[(size_t)b][p];
    return n ? s / n : -60.0;
  };
  std::vector<int> cuts{0};
  for (int b = lead + 4; b < bars - 3; b += 4) {  // no part under four bars at the end
    double most = 0;
    for (size_t p = 0; p < parts.size(); ++p) most = std::max(most, std::fabs(mean(b, b + 4, p) - mean(b - 4, b, p)));
    if (most > 6) cuts.push_back(b);
  }
  cuts.push_back(bars);
  double loudest = -200;
  std::vector<double> level;
  std::vector<bool> beats;
  for (size_t i = 0; i + 1 < cuts.size(); ++i) {
    double s = 0, d = 0;
    int heard = 0;  // silent bars (the lead-in, a tail) say nothing about how loud a part is
    for (int b = cuts[i]; b < cuts[i + 1]; ++b) {
      if (all[(size_t)b] > -50) { s += all[(size_t)b]; ++heard; }
      if (drums && all[(size_t)b] > -50) d += lev[(size_t)b][(size_t)(drums - parts.data())];
    }
    level.push_back(heard ? s / heard : -60);
    beats.push_back(!drums || (heard && d / heard > -45));
    loudest = std::max(loudest, level.back());
  }
  // what each stretch is; neighbours of one kind are one section (the lead-in bar belongs to what follows it)
  std::vector<std::string> kind;
  bool started = false;
  for (size_t i = 0; i < level.size(); ++i) {
    const bool full = beats[i] && level[i] > loudest - 1.5;
    started = started || full;
    if (!started && level[i] < loudest - 1.5) kind.push_back("Intro");
    else if (i + 1 == level.size() && level.size() > 1 && !full) kind.push_back("Outro");
    else if (!beats[i]) kind.push_back("Break");
    else kind.push_back(full ? "Drop" : "Part");
  }
  for (size_t i = 0; i < kind.size(); ++i) {
    if (!out.empty() && out.back().name == kind[i]) out.back().bars += cuts[i + 1] - cuts[i];
    else out.push_back({kind[i], cuts[i], cuts[i + 1] - cuts[i]});
  }
  // numbered where there are several of one kind
  std::vector<std::string> names;
  for (auto& o : out) names.push_back(o.name);
  for (size_t i = 0; i < out.size(); ++i) {
    if (std::count(names.begin(), names.end(), names[i]) < 2) continue;
    out[i].name += " " + std::to_string(std::count(names.begin(), names.begin() + (long)i + 1, names[i]));
  }
  return out;
}

Plan plan(const ai::Audio& song, std::vector<Part> parts, double silentDb) {
  Plan P;
  if (!song.frames() || song.sr <= 0) return P;
  Part rest = restOf(song, parts);
  // a part that is as good as silent gets no track; its sound goes back into the rest
  for (size_t i = 0; i < parts.size();) {
    if (db(power(parts[i].audio, 0, parts[i].audio.frames())) >= silentDb) { ++i; continue; }
    for (size_t c = 0; c < 2; ++c)
      for (size_t f = 0; f < rest.audio.frames(); ++f) rest.audio.ch[c][f] += parts[i].audio.ch[c][f];
    parts.erase(parts.begin() + (long)i);
  }
  const Part* drums = nullptr;
  for (auto& p : parts)
    if (p.key == "drums") drums = &p;
  double downbeat = 0;
  findGrid(ai::mono(drums ? drums->audio : ai::stereo(song)), song.sr, P.bpm, downbeat);
  const double bar = 240 / P.bpm;
  P.pad = downbeat > 0 ? (size_t)std::llround((bar - downbeat) * song.sr) : (size_t)std::llround(-downbeat * song.sr);
  P.parts = std::move(parts);
  P.parts.push_back(std::move(rest));
  for (auto& p : P.parts)
    for (auto& c : p.audio.ch) c.insert(c.begin(), P.pad, 0.f);
  P.frames = P.parts.back().audio.frames();
  P.bars = (int)std::ceil((double)P.frames / (bar * song.sr) - .02);
  // sections from the split parts; without a split, from the song
  P.sections = findSections(P.parts, song.sr, P.bpm, P.frames, P.pad ? 1 : 0);

  struct Read { const char* key; const char* name; const char* inst; const char* mode; double lo, hi; };
  static const Read reads[] = {{"drums", "Drum notes", "drums", "drums", 24, 96},   {"bass", "Bass notes", "bass", "melody", 24, 60},
                               {"piano", "Piano notes", "keys", "chords", 36, 96},  {"guitar", "Guitar notes", "pluck", "chords", 40, 88},
                               {"vocals", "Vocal notes", "pluck", "melody", 40, 88}, {"horns", "Horn notes", "saw", "melody", 40, 90},
                               {"other", "Other notes", "keys", "chords", 36, 96}};
  const double spb = 60 / P.bpm, beats = (double)P.frames / song.sr / spb;
  for (auto& p : P.parts)
    for (auto& r : reads) {
      if (p.key != r.key) continue;
      rest::A2mSettings s;
      s.mode = r.mode;
      s.lo = r.lo;
      s.hi = r.hi;
      s.thr = -48;
      const rest::Heard h = rest::hear(p.audio.ch, song.sr, spb, beats);
      Notes n{r.name, r.inst, rest::audioNotes(h, s)};
      if (!n.notes.empty()) P.notes.push_back(std::move(n));
    }
  return P;
}

}  // namespace fn::rebuild
