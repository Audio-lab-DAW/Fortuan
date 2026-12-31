// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "labs/lab_mixer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "frame/json.h"

namespace fn::labs {

LabMixer::LabMixer(double rate) : fRate(rate > 0 ? rate : 48000), fG(kGains), fS(kSrcs), fVal((size_t)kGains * kBlock) {
  for (int i = kGains; i-- > 0;) fFreeGains.push_back(i);
  for (int i = kSrcs; i-- > 0;) fFreeSrcs.push_back(i);
}
LabMixer::~LabMixer() = default;

// ------------------------------------------------------------------------------------------------ UI thread
void LabMixer::push() {
  while (!fWait.empty()) {
    const uint32_t w = fW.load(std::memory_order_relaxed);
    if (w - fR.load(std::memory_order_acquire) >= kRing) return;
    fRing[w % kRing] = fWait.front().get();
    fSent.emplace_back(fWait.front()->seq, std::move(fWait.front()));
    fWait.pop_front();
    fW.store(w + 1, std::memory_order_release);
  }
}

void LabMixer::order(const frame::Json& list) {
  auto batch = std::make_unique<Batch>();
  batch->seq = ++fSeq;
  auto num = [](const frame::Json& o, size_t i, double d = 0) {
    const double v = i < o.a.size() ? (o.a[i].type == frame::Json::Bool ? (o.a[i].b ? 1 : 0) : o.a[i].num(d)) : d;
    return std::isfinite(v) ? v : d;
  };
  auto frames = [&](double t) { return std::round(std::clamp(t, 0.0, 1e7) * fRate); };
  auto gainSlot = [&](double id) -> int {  // -1 the output, -2 nowhere
    if (id == 0) return -1;
    auto it = fGainSlot.find((int)id);
    return it == fGainSlot.end() ? -2 : it->second;
  };
  for (const frame::Json& o : list.a) {
    if (o.type != frame::Json::Arr || o.a.empty()) continue;
    const std::string k = o.a[0].str();
    const int id = (int)num(o, 1);
    Op p{};
    if (k == "b") {
      const double n = num(o, 3), ch = num(o, 2);
      if (n < 1 || n > 192000.0 * 600 || ch < 1) continue;
      auto b = std::make_shared<Buf>();
      b->ch = ch >= 2 ? 2 : 1;
      b->frames = (size_t)n;
      b->rate = num(o, 4, fRate);
      for (int c = 0; c < b->ch; ++c) b->v[c].assign(b->frames, 0.f);
      fBufs[id] = std::move(b);
      continue;
    }
    if (k == "g") {
      if (fFreeGains.empty() || fGainSlot.count(id)) continue;
      const int to = gainSlot(num(o, 2));
      const int s = fFreeGains.back();
      fFreeGains.pop_back();
      fGainSlot[id] = s;
      p.kind = 0; p.slot = s; p.to = to;
    } else if (k == "r") {
      const int s = gainSlot(id);
      if (s < 0) continue;
      p.kind = 7; p.slot = s; p.to = gainSlot(num(o, 2));
    } else if (k == "v" || k == "x") {
      const int s = gainSlot(id);
      if (s < 0) continue;
      p.kind = k == "v" ? 1 : 2; p.slot = s;
      if (k == "v") { p.k = std::clamp((int)num(o, 2), 0, 3); p.v = num(o, 3); p.t = frames(num(o, 4)); p.w = num(o, 5) * fRate; }
      else p.t = frames(num(o, 2));
    } else if (k == "s") {
      auto b = fBufs.find((int)num(o, 2));
      if (b == fBufs.end() || fFreeSrcs.empty() || fSrcSlot.count(id)) continue;
      const int s = fFreeSrcs.back();
      fFreeSrcs.pop_back();
      fSrcSlot[id] = s;
      const Buf& B = *b->second;
      p.kind = 3; p.slot = s; p.id = id; p.buf = &B; p.to = gainSlot(num(o, 3));
      p.t = num(o, 4) <= 0 ? -1 : frames(num(o, 4));
      p.v = std::clamp(num(o, 5) * B.rate, 0.0, (double)B.frames);
      p.k = num(o, 6) != 0;
      p.a = std::clamp(std::round(num(o, 7) * B.rate), 0.0, (double)B.frames);
      p.b = std::clamp(std::round(num(o, 8) * B.rate), 0.0, (double)B.frames);
      if (p.b <= p.a) { p.a = 0; p.b = (double)B.frames; }
      if (std::abs(p.v - std::round(p.v)) < 0.01) p.v = std::round(p.v);
      if (p.t >= 0 && (batch->first < 0 || p.t < batch->first)) batch->first = p.t;
    } else if (k == "e") {
      auto s = fSrcSlot.find(id);
      if (s == fSrcSlot.end()) continue;
      p.kind = 4; p.slot = s->second; p.id = id; p.t = num(o, 2) <= 0 ? -1 : frames(num(o, 2));
    } else if (k == "fg") {
      auto g = fGainSlot.find(id);
      if (g == fGainSlot.end()) continue;
      p.kind = 5; p.slot = g->second;
      fFreeGains.push_back(g->second);
      fGainSlot.erase(g);
    } else if (k == "fb") {
      auto b = fBufs.find(id);
      if (b == fBufs.end()) continue;
      p.kind = 6; p.buf = b->second.get();
      fOld.emplace_back(batch->seq, b->second);
      fBufs.erase(b);
    } else {
      continue;
    }
    batch->ops.push_back(p);
  }
  if (batch->ops.empty()) return;
  fWait.push_back(std::move(batch));
  push();
}

bool LabMixer::chunk(int buf, int channel, size_t at, const float* v, size_t n) {
  auto it = fBufs.find(buf);
  if (it == fBufs.end() || channel < 0 || channel >= it->second->ch) return false;
  std::vector<float>& to = it->second->v[channel];
  if (at > to.size() || n > to.size() - at) return false;
  std::memcpy(to.data() + at, v, n * sizeof(float));
  return true;
}

LabMixer::Tick LabMixer::poll() {
  Tick t;
  t.time = (double)fPage.load(std::memory_order_acquire) / fRate;
  uint32_t r = fEndR.load(std::memory_order_relaxed);
  while (r != fEndW.load(std::memory_order_acquire)) {
    const auto [id, slot] = fEnd[r % kRing];
    t.ended.push_back(id);
    fSrcSlot.erase(id);
    fFreeSrcs.push_back(slot);
    fEndR.store(++r, std::memory_order_release);
  }
  const uint64_t done = fDone.load(std::memory_order_acquire);
  while (!fSent.empty() && fSent.front().first <= done) fSent.pop_front();
  while (!fOld.empty() && fOld.front().first <= done) fOld.pop_front();
  push();
  return t;
}

// ------------------------------------------------------------------------------------------------ sound thread
void LabMixer::put(Gain& g, Ev e) {
  if (g.n == kEvents) { std::memmove(g.ev, g.ev + 1, sizeof(Ev) * (kEvents - 1)); --g.n; }
  int i = g.n++;
  for (; i > 0 && g.ev[i - 1].t > e.t; --i) g.ev[i] = g.ev[i - 1];
  g.ev[i] = e;
}

void LabMixer::take(Batch& b) {
  // The page plans a moment ahead. When its orders arrive later than that, its clock is held for as long, so that everything
  // it planned together still falls together.
  if (b.first >= 0 && (int64_t)b.first + fLag < fNow) fLag = fNow - (int64_t)b.first;
  for (const Op& o : b.ops) {
    const int64_t t = o.t < 0 ? fNow : std::max(fNow, (int64_t)o.t + fLag);
    switch (o.kind) {
      case 0: { Gain& g = fG[o.slot]; g = Gain{}; g.used = true; g.to = o.to; g.pt = fNow; break; }
      case 1: {
        Gain& g = fG[o.slot];
        if (o.k == 3) { g.n = 0; g.toward = false; g.cur = g.pv = (float)o.v; g.pt = fNow; break; }
        put(g, {t, (float)o.v, (float)std::max(1.0, o.w), (uint8_t)o.k});
        break;
      }
      case 2: { Gain& g = fG[o.slot]; while (g.n && g.ev[g.n - 1].t >= t) --g.n; break; }
      case 3: {
        Src& s = fS[o.slot];
        s = Src{};
        s.used = true; s.id = o.id; s.buf = o.buf; s.to = o.to; s.start = t; s.pos = o.v; s.step = o.buf->rate / fRate;
        s.loop = o.k != 0; s.a = o.a; s.b = o.b;
        break;
      }
      case 4: if (fS[o.slot].used && fS[o.slot].id == o.id) fS[o.slot].stop = t; break;
      case 7: fG[o.slot].to = o.to; break;
      case 5: fG[o.slot].used = false; break;
      case 6: for (Src& s : fS) if (s.used && s.buf == o.buf) { s.buf = nullptr; s.stop = 0; } break;
    }
  }
}

void LabMixer::gainBlock(int slot, int64_t from, int n) {
  Gain& g = fG[slot];
  float* out = &fVal[(size_t)slot * kBlock];
  int e = 0;  // events used up
  for (int i = 0; i < n; ++i) {
    const int64_t t = from + i;
    while (e < g.n && g.ev[e].t <= t) {
      const Ev& x = g.ev[e++];
      if (x.kind == 2) { g.toward = true; g.aim = x.v; g.k = 1 - std::exp(-1.f / x.tc); }
      else { g.toward = false; g.cur = x.v; }
      g.pt = t; g.pv = g.cur;
    }
    if (e < g.n && g.ev[e].kind == 1) {
      g.cur = g.pv + (g.ev[e].v - g.pv) * (float)((double)(t - g.pt) / (double)(g.ev[e].t - g.pt));
    } else if (g.toward) {
      g.cur += (g.aim - g.cur) * g.k;
      if (std::abs(g.aim - g.cur) < 1e-6f) { g.cur = g.aim; g.toward = false; }
    }
    out[i] = g.cur;
  }
  if (e) { std::memmove(g.ev, g.ev + e, sizeof(Ev) * (g.n - e)); g.n -= e; }
}

void LabMixer::render(float* L, float* R, int n) {
  std::memset(L, 0, sizeof(float) * n);
  std::memset(R, 0, sizeof(float) * n);
  uint32_t r = fR.load(std::memory_order_relaxed);
  while (r != fW.load(std::memory_order_acquire)) {
    Batch* b = fRing[r % kRing];
    take(*b);
    const uint64_t seq = b->seq;
    fR.store(++r, std::memory_order_release);
    fDone.store(seq, std::memory_order_release);
  }
  for (int at = 0; at < n; at += kBlock) {
    const int m = std::min(kBlock, n - at);
    for (int i = 0; i < kGains; ++i) if (fG[i].used) gainBlock(i, fNow, m);
    for (int slot = 0; slot < kSrcs; ++slot) {
      Src& s = fS[slot];
      if (!s.used) continue;
      const float* chain[kChain];
      int nc = 0;
      bool heard = true;
      for (int g = s.to; g != -1; g = fG[g].to) {
        if (g < 0 || !fG[g].used || nc == kChain) { heard = false; break; }
        chain[nc++] = &fVal[(size_t)g * kBlock];
      }
      bool over = !s.buf;
      const bool one = s.step == 1;
      for (int i = 0; i < m && !over; ++i) {
        const int64_t t = fNow + i;
        if (t >= s.stop) { over = true; break; }
        if (t < s.start) continue;
        if (s.loop && s.pos >= s.b) s.pos = s.a + std::fmod(s.pos - s.a, s.b - s.a);
        const size_t p = (size_t)s.pos;
        if (p >= s.buf->frames) { over = true; break; }
        if (heard) {
          float l = s.buf->v[0][p], q = s.buf->ch > 1 ? s.buf->v[1][p] : l;
          if (!one) {  // a sound of another rate than the page's own
            const size_t p2 = s.loop && p + 1 >= (size_t)s.b ? (size_t)s.a : std::min(p + 1, s.buf->frames - 1);
            const float f = (float)(s.pos - (double)p);
            const float l2 = s.buf->v[0][p2], q2 = s.buf->ch > 1 ? s.buf->v[1][p2] : l2;
            l += (l2 - l) * f; q += (q2 - q) * f;
          }
          float v = 1;
          for (int c = 0; c < nc; ++c) v *= chain[c][i];
          L[at + i] += l * v;
          R[at + i] += q * v;
        }
        s.pos += s.step;
      }
      if (over) {
        const uint32_t w = fEndW.load(std::memory_order_relaxed);
        if (w - fEndR.load(std::memory_order_acquire) < kRing) {  // full: said in the next block
          fEnd[w % kRing] = {s.id, slot};
          s.used = false;
          fEndW.store(w + 1, std::memory_order_release);
        }
      }
    }
    fNow += m;
  }
  fPage.store(std::max<int64_t>(0, fNow - fLag), std::memory_order_release);
}

// ------------------------------------------------------------------------------------------------
bool floatsFrom64(const std::string& s, std::vector<float>& out) {
  static const auto table = [] {
    std::vector<int8_t> t(256, -1);
    const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i) t[(uint8_t)a[i]] = (int8_t)i;
    return t;
  }();
  std::vector<uint8_t> b;
  b.reserve(s.size() / 4 * 3);
  uint32_t v = 0;
  int bits = 0;
  for (unsigned char c : s) {
    if (c == '=') break;
    if (table[c] < 0) return false;
    v = v << 6 | (uint32_t)table[c];
    if ((bits += 6) >= 8) { bits -= 8; b.push_back((uint8_t)(v >> bits)); }
  }
  if (b.size() % 4) return false;
  out.resize(b.size() / 4);
  std::memcpy(out.data(), b.data(), b.size());
  return true;
}

}  // namespace fn::labs
