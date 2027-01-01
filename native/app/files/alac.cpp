// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "files/alac.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace fn::files {
namespace {

// Bits from the front of a packet; past the end they read as 0 and `over` says so, so a damaged file never reads outside.
struct BitReader {
  const uint8_t* p;
  size_t bits, at = 0;
  bool over = false;
  explicit BitReader(std::string_view s) : p((const uint8_t*)s.data()), bits(s.size() * 8) {}
  uint32_t peek(int n) const {
    uint64_t v = 0;
    const size_t byte = at >> 3;
    for (size_t i = 0; i < 5; ++i) v = v << 8 | (byte + i < bits / 8 ? p[byte + i] : 0);
    return n ? (uint32_t)((v >> (40 - (int)(at & 7) - n)) & ((1ull << n) - 1)) : 0;
  }
  void skip(size_t n) { at += n; if (at > bits) { at = bits; over = true; } }
  uint32_t get(int n) { const uint32_t v = peek(n); skip((size_t)n); return v; }
  int32_t sget(int n) { return n ? (int32_t)(get(n) << (32 - n)) >> (32 - n) : 0; }
};

struct Config {
  uint32_t frames = 0, rate = 0;
  int depth = 0, pb = 0, mb = 0, kb = 0, ch = 0;
};

// one number of the adaptive Golomb code: up to 8 ones, a zero, k bits; 9 ones = the plain number in `plain` bits
uint32_t golomb(BitReader& b, int k, int plain) {
  uint32_t ones = 0;
  while (ones < 9 && b.peek(1)) { b.skip(1); ++ones; }
  if (ones == 9) return b.get(plain);
  b.skip(1);
  if (k <= 1) return k ? ones : 0;
  const uint32_t v = b.peek(k), m = (1u << k) - 1;
  if (v < 2) { b.skip((size_t)k - 1); return ones * m; }
  b.skip((size_t)k);
  return ones * m + v - 1;
}

void residuals(BitReader& b, std::vector<int32_t>& out, int bits, const Config& c, int factor) {
  const uint32_t pb = (uint32_t)(c.pb * factor / 4);
  uint32_t mean = (uint32_t)c.mb;
  int sign = 0;
  for (size_t i = 0; i < out.size() && !b.over;) {
    const int k = std::min(c.kb, 31 - std::countl_zero((mean >> 9) + 3));
    const uint32_t n = golomb(b, k, bits), v = n + (uint32_t)sign;
    const int32_t half = (int32_t)((v + 1) >> 1);
    out[i++] = v & 1 ? -half : half;
    mean = n > 0xffff ? 0xffff : pb * v + mean - ((pb * mean) >> 9);
    sign = 0;
    if ((mean << 2) >= 512 || i >= out.size()) continue;
    // quiet: a run of zeros
    const int z = std::countl_zero(mean) - 24 + (int)((mean + 16) >> 6);
    const uint32_t run = golomb(b, std::clamp(std::min(z, c.kb), 0, 24), 16);
    i = std::min(out.size(), i + run);  // they are 0 already
    sign = run < 65535 ? 1 : 0;
    mean = 0;
  }
}

int32_t wrap(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }

// the predictor turned back: each sample from the `order` ones before it, the coefficients learning on the way
void unpredict(std::vector<int32_t>& x, std::vector<int32_t>& coef, int shift, int bits) {
  const size_t n = x.size(), order = coef.size();
  if (n < 2 || !order) return;
  if (order == 31) {  // plain differences
    for (size_t i = 1; i < n; ++i) x[i] = wrap((uint32_t)x[i] + (uint32_t)x[i - 1], bits);
    return;
  }
  for (size_t i = 1; i <= order && i < n; ++i) x[i] = wrap((uint32_t)x[i] + (uint32_t)x[i - 1], bits);
  const uint32_t round = shift ? 1u << (shift - 1) : 0;
  for (size_t i = order + 1; i < n; ++i) {
    const int32_t top = x[i - order - 1];
    uint32_t sum = round;
    for (size_t k = 0; k < order; ++k) sum += (uint32_t)coef[k] * ((uint32_t)x[i - 1 - k] - (uint32_t)top);
    int64_t left = x[i];
    const int way = left > 0 ? 1 : left < 0 ? -1 : 0;
    x[i] = wrap((uint32_t)left + (uint32_t)top + (uint32_t)((int32_t)sum >> shift), bits);
    for (size_t k = order; way && k-- > 0;) {
      const int64_t d = (int64_t)top - x[i - 1 - k];
      const int s = d > 0 ? 1 : d < 0 ? -1 : 0;
      coef[k] = (int16_t)(coef[k] - way * s);
      left -= (int64_t)(order - k) * ((int64_t)(way * s) * d >> shift);
      if (way > 0 ? left <= 0 : left >= 0) break;
    }
  }
}

// one element: one channel, or two that belong together
bool element(BitReader& b, const Config& c, int chans, std::vector<int32_t> (&out)[2]) {
  b.skip(4 + 12);
  const uint32_t head = b.get(4);
  const int low = (int)(head >> 1 & 3) * 8;  // bits kept apart, as they are
  const bool plain = head & 1;
  const size_t n = head & 8 ? b.get(32) : c.frames;
  if (n > c.frames || low >= c.depth) return false;
  for (int k = 0; k < chans; ++k) out[k].assign(n, 0);
  if (plain) {
    for (size_t i = 0; i < n; ++i) for (int k = 0; k < chans; ++k) out[k][i] = b.sget(c.depth);
    return !b.over;
  }
  const int bits = c.depth - low + (chans == 2 ? 1 : 0);
  if (bits > 32) return false;
  const int mixBits = (int)b.get(8), mixRes = b.sget(8);
  int mode[2], shift[2], factor[2];
  std::vector<int32_t> coef[2];
  for (int k = 0; k < chans; ++k) {
    mode[k] = (int)b.get(4);
    shift[k] = (int)b.get(4);
    factor[k] = (int)b.get(3);
    coef[k].resize(b.get(5));
    for (auto& v : coef[k]) v = b.sget(16);
  }
  BitReader rest = b;
  if (low) b.skip((size_t)low * n * (size_t)chans);
  for (int k = 0; k < chans; ++k) {
    residuals(b, out[k], bits, c, factor[k]);
    if (mode[k]) { std::vector<int32_t> diff(31); unpredict(out[k], diff, 0, bits); }
    unpredict(out[k], coef[k], shift[k], bits);
  }
  if (b.over || mixBits > 31) return false;
  if (chans == 2 && mixRes) {
    for (size_t i = 0; i < n; ++i) {
      const int32_t u = out[0][i], v = out[1][i], l = (int32_t)((int64_t)u + v - (((int64_t)mixRes * v) >> mixBits));
      out[0][i] = l;
      out[1][i] = (int32_t)((uint32_t)l - (uint32_t)v);
    }
  }
  if (low) for (size_t i = 0; i < n; ++i) for (int k = 0; k < chans; ++k) out[k][i] = (int32_t)((uint32_t)out[k][i] << low | rest.get(low));
  return true;
}
}  // namespace

bool decodeAlac(const std::string& cfg, const std::vector<std::string_view>& packets, double skip, double len, int64_t maxFrames,
                std::vector<float>& L, std::vector<float>& R, double& sr, int64_t& total, std::string& err) {
  L.clear();
  R.clear();
  err = "the Apple Lossless sound could not be read";
  if (cfg.size() < 24) return false;
  BitReader h(cfg);
  Config c;
  c.frames = h.get(32);
  h.skip(8);
  c.depth = (int)h.get(8);
  c.pb = (int)h.get(8);
  c.mb = (int)h.get(8);
  c.kb = (int)h.get(8);
  c.ch = (int)h.get(8);
  h.skip(16 + 32 + 32);
  c.rate = h.get(32);
  if (!c.frames || c.frames > 1 << 16 || (c.depth != 16 && c.depth != 20 && c.depth != 24 && c.depth != 32) || !c.ch || c.ch > 8 || c.kb > 24) return false;
  if (c.rate) sr = c.rate;
  const float scale = (float)std::ldexp(1.0, 1 - c.depth);
  // a damaged file can say any time at all: far beyond any sound it means the same as this
  constexpr double kFar = 1e12;
  len = std::min(len, kFar);
  int64_t drop = skip > 0 ? (int64_t)std::llround(std::min(skip, kFar)) : 0, end = maxFrames;
  if (len > 0) end = std::min(end, (int64_t)std::llround(len));
  std::vector<int32_t> el[2];
  std::vector<float> got[2];
  bool whole = true;
  for (const auto& p : packets) {
    if ((int64_t)L.size() >= end) { whole = false; break; }
    BitReader b(p);
    got[1].clear();  // if this packet has no right channel, fill it with silence below
    int have = 0;
    size_t n = 0;
    bool ok = true;
    while (ok && have < c.ch && b.at + 3 <= b.bits) {
      const uint32_t tag = b.get(3);
      if (tag == 7) break;
      if (tag == 4) {  // data for others
        b.skip(4);
        const bool align = b.get(1);
        size_t k = b.get(8);
        if (k == 255) k += b.get(8);
        if (align) b.skip((8 - (b.at & 7)) & 7);
        b.skip(k * 8);
        continue;
      }
      if (tag == 6) { size_t k = b.get(4); if (k == 15) k += b.get(8) - 1; b.skip(k * 8); continue; }
      if (tag != 0 && tag != 1 && tag != 3) { ok = false; break; }
      const int chans = tag == 1 ? 2 : 1;
      ok = element(b, c, chans, el);
      for (int k = 0; ok && k < chans; ++k, ++have) {
        if (have > 1) continue;
        if (have == 0) n = el[k].size();  // the first channel says how long the packet is
        got[have].assign(n, 0.f);
        for (size_t i = 0; i < std::min(n, el[k].size()); ++i) got[have][i] = (float)el[k][i] * scale;
      }
    }
    if (!ok || !have) { n = c.frames; for (auto& g : got) g.assign(n, 0.f); }  // a damaged packet is silent and keeps the time
    const size_t from = (size_t)std::min<int64_t>(drop, (int64_t)n);
    drop -= (int64_t)from;
    const size_t take = (size_t)std::min<int64_t>((int64_t)(n - from), end - (int64_t)L.size());
    L.insert(L.end(), got[0].begin() + (long)from, got[0].begin() + (long)(from + take));
    if (c.ch > 1) { got[1].resize(n); R.insert(R.end(), got[1].begin() + (long)from, got[1].begin() + (long)(from + take)); }
  }
  if (L.empty()) return false;
  total = len > 0 ? (int64_t)std::llround(len) : whole ? (int64_t)L.size() : (int64_t)packets.size() * c.frames;
  if (whole) total = (int64_t)L.size();
  err.clear();
  return true;
}

}  // namespace fn::files
