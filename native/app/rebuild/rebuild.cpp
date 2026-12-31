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

double closeness(const ai::Audio& a, const ai::Audio& b) {
  if (a.sr <= 0) return 0;
  const size_t n = std::max(a.frames(), b.frames()), step = std::max<size_t>(1, (size_t)(a.sr / 100));
  auto bands = [&](const ai::Audio& s) {
    std::vector<double> out;
    std::vector<float> x = ai::mono(s);
    x.resize(n, 0.f);
    const double kl = 1 - std::exp(-2 * ai::kPi * 150 / a.sr), kh = 1 - std::exp(-2 * ai::kPi * 4000 / a.sr);
    double lo = 0, mid = 0, e[3] = {0, 0, 0};
    for (size_t i = 0; i < n; ++i) {
      lo += kl * (x[i] - lo);
      mid += kh * (x[i] - mid);
      const double v[3] = {lo, mid - lo, x[i] - mid};
      for (int k = 0; k < 3; ++k) e[k] += v[k] * v[k];
      if ((i + 1) % step == 0 || i + 1 == n)
        for (double& q : e) { out.push_back(std::sqrt(q / (double)step)); q = 0; }
    }
    return out;
  };
  const std::vector<double> x = bands(a), y = bands(b);
  double off = 0, all = 0;
  for (size_t i = 0; i < x.size() && i < y.size(); ++i) { off += std::fabs(x[i] - y[i]); all += std::max(x[i], y[i]); }
  return all > 1e-9 ? 1 - off / all : 0;
}

Kit drumKit(const ai::Audio& drums, const std::vector<rest::HeardNote>& heard, double bpm) {
  Kit K;
  const size_t n = drums.frames();
  if (!n || drums.sr <= 0 || heard.empty()) return K;
  const double sr = drums.sr, spb = 60 / bpm;
  const std::vector<float> x = ai::mono(drums);
  // where a hit really starts: the first sample near the read time that reaches a fifth of what follows
  auto onset = [&](double sec) {
    const size_t from = (size_t)std::max(0.0, (sec - .03) * sr), to = std::min(n, (size_t)std::max(0.0, (sec + .05) * sr));
    float top = 0;
    for (size_t i = from; i < to; ++i) top = std::max(top, std::fabs(x[i]));
    for (size_t i = from; i < to; ++i)
      if (std::fabs(x[i]) >= .2f * top) return i;
    return from;
  };
  // low (under 150 Hz), middle and high (over 4 kHz), over the whole part
  std::vector<float> band[3];
  {
    for (auto& b : band) b.resize(n);
    const double kl = 1 - std::exp(-2 * ai::kPi * 150 / sr), kh = 1 - std::exp(-2 * ai::kPi * 4000 / sr);
    double lo = 0, mid = 0;
    for (size_t i = 0; i < n; ++i) {
      lo += kl * (x[i] - lo);
      mid += kh * (x[i] - mid);
      band[0][i] = (float)lo;
      band[1][i] = (float)(mid - lo);
      band[2][i] = (float)(x[i] - mid);
    }
  }
  auto energy = [&](const std::vector<float>& v, size_t from, size_t to) {
    double e = 0;
    for (size_t j = from; j < to; ++j) e += (double)v[j] * v[j];
    return to > from ? e / (double)(to - from) : 0;
  };
  // Hits: what the reader heard, and every sudden rise in one of the bands (it misses quiet hats between loud kicks).
  struct Event { size_t at = 0, end = 0; int kind = -1; double loud = 0, share[3] = {0, 0, 0}; };
  std::vector<rest::HeardNote> in = heard;
  std::sort(in.begin(), in.end(), [](const rest::HeardNote& a, const rest::HeardNote& b) { return a.s < b.s; });
  std::vector<Event> ev;
  std::vector<double> times;
  for (auto& h : in) times.push_back(h.s * spb);
  const size_t hop = std::max<size_t>(1, (size_t)(.005 * sr));
  for (auto& b : band) {
    std::vector<double> f;
    for (size_t i = 0; i + hop <= n; i += hop) f.push_back(energy(b, i, i + hop));
    const double top = f.empty() ? 0 : *std::max_element(f.begin(), f.end());
    for (size_t i = 1; i < f.size(); ++i) {
      double was = f[i - 1];
      for (size_t j = i - std::min<size_t>(i, 6); j < i; ++j) was = std::max(was, f[j]);
      if (f[i] > .03 * top && f[i] > 6 * was) times.push_back((double)(i * hop) / sr);
    }
  }
  std::sort(times.begin(), times.end());
  double last = -1;
  for (double t : times) {
    if (!ev.empty() && t - last < .045) continue;  // within 45 ms: one hit
    const size_t at = onset(t);
    if (at >= n || (!ev.empty() && at <= ev.back().at + (size_t)(.03 * sr))) continue;
    last = t;
    ev.push_back({at});
  }
  // What a hit is: what each band gains at its start, so that the tail of the hit before it does not count.
  for (size_t i = 0; i < ev.size(); ++i) {
    Event& e = ev[i];
    const size_t next = i + 1 < ev.size() ? ev[i + 1].at : n;
    e.end = std::min(next, e.at + (size_t)(1.2 * sr));
    e.loud = std::sqrt(energy(x, e.at, std::min(e.end, e.at + (size_t)(.06 * sr))));
    double sum = 0;
    for (int k = 0; k < 3; ++k) {
      const size_t before = e.at - std::min(e.at, (size_t)(.02 * sr));
      e.share[k] = std::max(0.0, energy(band[k], e.at, std::min(e.end, e.at + (size_t)(.04 * sr))) - energy(band[k], before, e.at));
      sum += e.share[k];
    }
    for (double& v : e.share) v = sum > 0 ? v / sum : 0;
  }
  double loudest = 0;  // what is 30 dB under the loudest hit is another part bleeding through, not a hit
  for (auto& e : ev) loudest = std::max(loudest, e.loud);
  ev.erase(std::remove_if(ev.begin(), ev.end(), [&](const Event& e) { return e.loud < .03 * loudest; }), ev.end());
  // hits that share their make-up are one kind; sixteen pads at most
  struct Kind { double share[3]; int count; };
  std::vector<Kind> kinds;
  for (auto& e : ev) {
    if (e.loud <= 1e-4) continue;
    int nearest = -1;
    double d = 9;
    for (size_t k = 0; k < kinds.size(); ++k) {
      double v = 0;
      for (int b = 0; b < 3; ++b) v += std::fabs(kinds[k].share[b] - e.share[b]);
      if (v < d) { d = v; nearest = (int)k; }
    }
    if (nearest < 0 || (d > .45 && kinds.size() < 16)) { kinds.push_back({{e.share[0], e.share[1], e.share[2]}, 1}); e.kind = (int)kinds.size() - 1; continue; }
    Kind& k = kinds[(size_t)nearest];
    for (int b = 0; b < 3; ++b) k.share[b] += (e.share[b] - k.share[b]) / (k.count + 1);
    ++k.count;
    e.kind = nearest;
  }
  auto nameOf = [](const Kind& k) {
    return std::string(k.share[0] > .6 ? "Kick" : k.share[2] > .5 ? "Hat" : k.share[1] > .5 ? "Snare" : k.share[0] > .25 && k.share[2] > .25 ? "Kick + Hat" : "Perc");
  };
  ai::Audio played;
  played.sr = sr;
  played.ch.assign(2, std::vector<float>(n, 0.f));
  for (int kind = 0; kind < (int)kinds.size(); ++kind) {
    std::vector<double> louds;
    for (auto& e : ev)
      if (e.kind == kind && e.loud > 1e-4) louds.push_back(e.loud);
    if (louds.empty()) continue;
    std::sort(louds.begin(), louds.end());
    // the loudest hit but for the odd freak one: a few loud reads must not turn a whole pad up
    const double mid = louds[louds.size() / 2], top = louds[(size_t)(.9 * (double)(louds.size() - 1))];
    // The pad is as long as hits of its kind usually have room for: the kit plays a sample to its end, so longer ones
    // would pile up on each other.
    std::vector<size_t> lens;
    for (auto& e : ev)
      if (e.kind == kind && e.loud > 1e-4) lens.push_back(e.end - e.at);
    std::sort(lens.begin(), lens.end());
    const size_t len = std::min(lens[lens.size() / 2], (size_t)(.6 * sr));
    const Event* best = nullptr;  // the hit to keep: that long at least, its level nearest the usual one
    for (auto& e : ev)
      if (e.kind == kind && e.loud > 1e-4 && e.end - e.at >= len && (!best || std::fabs(e.loud - mid) < std::fabs(best->loud - mid))) best = &e;
    if (!best) continue;
    Pad p;
    const std::string base = nameOf(kinds[(size_t)kind]);
    int same = 1;
    for (auto& other : K.pads)
      if (other.name.compare(0, base.size(), base) == 0 && (other.name.size() == base.size() || std::isdigit((unsigned char)other.name.back()))) ++same;
    p.name = same > 1 ? base + " " + std::to_string(same) : base;
    p.shot.sr = sr;
    float peak = 0;
    for (auto& ch : drums.ch)
      for (size_t j = best->at; j < best->at + len; ++j) peak = std::max(peak, std::fabs(ch[j]));
    const float gain = std::min((float)(top / best->loud), peak > 0 ? .99f / peak : 1.f);  // never past full scale
    for (size_t c = 0; c < 2; ++c) {
      const std::vector<float>& src = drums.ch[std::min(c, drums.ch.size() - 1)];
      p.shot.ch.emplace_back(src.begin() + (long)best->at, src.begin() + (long)(best->at + len));
      for (float& v : p.shot.ch.back()) v *= gain;
    }
    const int note = 36 + (int)K.pads.size();
    for (auto& e : ev) {
      if (e.kind != kind || e.loud <= 1e-4) continue;
      const double v = std::min(1.0, std::max(.05, e.loud / top));
      const double secs = (double)p.shot.frames() / sr;
      K.notes.push_back({(double)e.at / sr / spb, secs / spb, v, note});
      for (size_t c = 0; c < 2; ++c)
        for (size_t j = 0; j < p.shot.frames() && e.at + j < n; ++j) played.ch[c][e.at + j] += (float)v * p.shot.ch[c][j];
    }
    K.pads.push_back(std::move(p));
  }
  std::sort(K.notes.begin(), K.notes.end(), [](const rest::HeardNote& a, const rest::HeardNote& b) { return a.s < b.s; });
  if (!K.pads.empty()) K.closeness = closeness(drums, played);
  return K;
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
      if (s.mode == "drums") s.q = "off";  // hits where they are, not on the grid
      const rest::Heard h = rest::hear(p.audio.ch, song.sr, spb, beats);
      Notes n{r.name, r.inst, rest::audioNotes(h, s)};
      if (p.key == "drums") P.kit = drumKit(p.audio, n.notes, P.bpm);
      if (!n.notes.empty()) P.notes.push_back(std::move(n));
    }
  return P;
}

}  // namespace fn::rebuild
