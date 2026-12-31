// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NGP clipfx): see audio.h.
#include "clipfx/audio.h"

#include "../../common/wav64.h"
#include "../../dsp/al_level.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace fn::clipfx {

Buf Buf::slice(size_t a, size_t n) const {
  Buf o;
  o.sr = sr;
  for (const auto& c : ch) {
    std::vector<float> x(n, 0.f);
    for (size_t i = 0; i < n && a + i < c.size(); ++i) x[i] = c[a + i];
    o.ch.push_back(std::move(x));
  }
  return o;
}
float Buf::peak() const {
  float p = 0;
  for (const auto& c : ch) p = std::max(p, al::dsp::peak(c.data(), c.size()));
  return p;
}
double Buf::rms() const {
  double s = 0;
  size_t n = 0;
  for (const auto& c : ch) { s += al::dsp::sumSquares(c.data(), c.size()); n += c.size(); }
  return n ? std::sqrt(s / (double)n) : 0;
}
double dbToGain(double db) { return std::pow(10.0, db / 20.0); }

std::string hashHex(const std::string& s) {
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
  char b[20];
  std::snprintf(b, sizeof b, "%016llx", (unsigned long long)h);
  return b;
}

bool readWav(const std::string& path, Buf& out, std::string* err) {
  auto fail = [&](const char* e) { if (err) *err = e; return false; };
  std::ifstream f(path, std::ios::binary);
  if (!f) return fail("cannot open the WAV file");
  std::string d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  al::wav64::Info w;
  if (const char* e = al::wav64::find([&d](uint64_t at, void* to, size_t n) { if (at > d.size() || n > d.size() - at) return false; std::memcpy(to, d.data() + at, n); return true; }, d.size(), w))
    return fail(std::strcmp(e, "not a WAV file") ? "the WAV file has no audio" : e);
  const int fmt = w.fmt, ch = w.ch, bits = w.bits;
  const uint32_t sr = w.sr;
  const size_t dataAt = (size_t)w.at, dataLen = (size_t)w.len;
  if (ch < 1 || !sr) return fail("the WAV file has no audio");
  int bps = bits / 8;
  if (!((fmt == 3 && bits == 32) || (fmt == 1 && (bits == 16 || bits == 24 || bits == 32)))) return fail("unsupported WAV format");
  size_t frames = dataLen / (size_t)(bps * ch);
  int keep = std::min(ch, 2);
  out.sr = sr;
  out.ch.assign((size_t)keep, std::vector<float>(frames));
  const unsigned char* b = (const unsigned char*)d.data() + dataAt;
  for (size_t i = 0; i < frames; ++i)
    for (int c = 0; c < keep; ++c) {
      const unsigned char* s = b + (i * ch + c) * bps;
      float v = 0;
      if (fmt == 3) std::memcpy(&v, s, 4);
      else if (bits == 16) v = (int16_t)(s[0] | (s[1] << 8)) / 32768.f;
      else if (bits == 24) { int32_t x = (s[0] << 8) | (s[1] << 16) | (s[2] << 24); v = (x >> 8) / 8388608.f; }
      else { int32_t x; std::memcpy(&x, s, 4); v = (float)(x / 2147483648.0); }
      out.ch[c][i] = v;
    }
  return true;
}

bool writeWav(const std::string& path, const Buf& b) {
  std::string tmp = path + ".part";
  {
    std::ofstream f(tmp, std::ios::binary);
    if (!f) return false;
    const uint32_t ch = (uint32_t)std::max(1, b.channels());
    const size_t n = (size_t)b.frames();
    uint8_t h[al::wav64::kRoom];
    f.write((const char*)h, (std::streamsize)al::wav64::head(h, (uint32_t)b.sr, ch, n, false));
    std::vector<float> il(n * ch, 0.f);
    for (size_t i = 0; i < n; ++i)
      for (uint32_t c = 0; c < ch && c < b.ch.size(); ++c) il[i * ch + c] = b.ch[c][i];
    f.write((const char*)il.data(), (std::streamsize)il.size() * 4);
    if (!f) return false;
  }
  std::remove(path.c_str());
  return std::rename(tmp.c_str(), path.c_str()) == 0;
}

}  // namespace fn::clipfx
