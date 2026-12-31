// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what the app and a phone used as microphone say to each other, locked with AES-256-GCM, so that the server
// between them (phone/) passes on what it can't read. The secret stands in the code on screen and nowhere else.
// phone/public/lock.js is the other side and says how a parcel is made up. Small and plain: a few hundred kilobytes a minute.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "../model/sha256.h"

namespace fn::phone {

using Bytes = std::vector<uint8_t>;

class Gcm {  // NIST SP 800-38D, 12 byte iv, 16 byte tag at the end
 public:
  explicit Gcm(const uint8_t key[32]) {
    const uint8_t* S = sbox();
    std::memcpy(fK, key, 32);
    uint8_t rc = 1;
    for (int i = 32; i < 240; i += 4) {
      uint8_t t[4];
      std::memcpy(t, fK + i - 4, 4);
      if (i % 32 == 0) {
        const uint8_t a = t[0];
        t[0] = S[t[1]] ^ rc, t[1] = S[t[2]], t[2] = S[t[3]], t[3] = S[a];
        rc = twice(rc);
      } else if (i % 32 == 16) for (uint8_t& b : t) b = S[b];
      for (int k = 0; k < 4; ++k) fK[i + k] = fK[i + k - 32] ^ t[k];
    }
    uint8_t h[16] = {};
    block(h);
    fH[0] = load(h), fH[1] = load(h + 8);
  }
  Bytes seal(const uint8_t iv[12], const Bytes& in) const {
    Bytes o = in;
    count(iv, o.data(), o.size());
    uint8_t tag[16];
    sum(iv, o.data(), o.size(), tag);
    o.insert(o.end(), tag, tag + 16);
    return o;
  }
  bool open(const uint8_t iv[12], const uint8_t* in, size_t n, Bytes* out) const {
    if (n < 16) return false;
    uint8_t tag[16], bad = 0;
    sum(iv, in, n - 16, tag);
    for (int i = 0; i < 16; ++i) bad |= tag[i] ^ in[n - 16 + i];
    if (bad) return false;
    out->assign(in, in + n - 16);
    count(iv, out->data(), out->size());
    return true;
  }

 private:
  static uint8_t twice(uint8_t x) { return (uint8_t)(x << 1 ^ (x >> 7) * 0x1b); }
  static const uint8_t* sbox() {
    static const std::array<uint8_t, 256> t = [] {
      std::array<uint8_t, 256> s{};
      uint8_t p = 1, q = 1;
      do {  // p runs through every number, q is one divided by it
        p = p ^ twice(p);
        q ^= q << 1, q ^= q << 2, q ^= q << 4;
        if (q & 0x80) q ^= 0x09;
        const auto turn = [&](int n) { return (uint8_t)(q << n | q >> (8 - n)); };
        s[p] = q ^ turn(1) ^ turn(2) ^ turn(3) ^ turn(4) ^ 0x63;
      } while (p != 1);
      s[0] = 0x63;
      return s;
    }();
    return t.data();
  }
  void block(uint8_t b[16]) const {
    const uint8_t* S = sbox();
    const auto add = [&](int r) { for (int i = 0; i < 16; ++i) b[i] ^= fK[16 * r + i]; };
    add(0);
    for (int r = 1; r <= 14; ++r) {
      uint8_t t[16];
      for (int i = 0; i < 16; ++i) t[i] = S[b[(i + 4 * (i % 4)) % 16]];
      if (r < 14)
        for (int c = 0; c < 16; c += 4) {
          const uint8_t a = t[c], all = t[c] ^ t[c + 1] ^ t[c + 2] ^ t[c + 3];
          for (int k = 0; k < 4; ++k) b[c + k] = t[c + k] ^ all ^ twice(t[c + k] ^ (k < 3 ? t[c + k + 1] : a));
        }
      else std::memcpy(b, t, 16);
      add(r);
    }
  }
  static uint64_t load(const uint8_t* p) { uint64_t v = 0; for (int i = 0; i < 8; ++i) v = v << 8 | p[i]; return v; }
  void counter(const uint8_t iv[12], uint32_t n, uint8_t b[16]) const {
    std::memcpy(b, iv, 12);
    for (int i = 0; i < 4; ++i) b[12 + i] = (uint8_t)(n >> (24 - 8 * i));
    block(b);
  }
  void count(const uint8_t iv[12], uint8_t* x, size_t n) const {
    uint8_t b[16];
    for (size_t i = 0; i < n; ++i) {
      if (i % 16 == 0) counter(iv, (uint32_t)(i / 16) + 2, b);
      x[i] ^= b[i % 16];
    }
  }
  void times(uint64_t y[2]) const {
    uint64_t z0 = 0, z1 = 0, v0 = fH[0], v1 = fH[1];
    for (int i = 0; i < 128; ++i) {
      const uint64_t on = 0 - (y[i / 64] >> (63 - i % 64) & 1), low = 0 - (v1 & 1);
      z0 ^= v0 & on, z1 ^= v1 & on;
      v1 = v1 >> 1 | v0 << 63;
      v0 = v0 >> 1 ^ (low & 0xe100000000000000ull);
    }
    y[0] = z0, y[1] = z1;
  }
  void sum(const uint8_t iv[12], const uint8_t* x, size_t n, uint8_t tag[16]) const {
    uint64_t y[2] = {0, 0};
    for (size_t i = 0; i < n; i += 16) {
      uint8_t b[16] = {};
      std::memcpy(b, x + i, n - i < 16 ? n - i : 16);
      y[0] ^= load(b), y[1] ^= load(b + 8);
      times(y);
    }
    y[1] ^= (uint64_t)n * 8;
    times(y);
    counter(iv, 1, tag);
    for (int i = 0; i < 16; ++i) tag[i] ^= (uint8_t)(y[i / 8] >> (56 - 8 * (i % 8)));
  }
  uint8_t fK[240];
  uint64_t fH[2];
};

inline std::string b64url(const uint8_t* p, size_t n) {
  static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string s;
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
    for (size_t j = 0; j < 4 && i + j <= n; ++j) s += k[v >> (18 - 6 * j) & 63];
  }
  return s;
}

// One end of the line. Not for two threads at once.
class Lock {
 public:
  enum Kind : uint8_t { Words = 0, Sound = 1 };
  struct Parcel { uint8_t kind = 0; Bytes body; };
  // secret: 16 bytes; me: 2 = Fortuan, 1 = the phone (tests)
  explicit Lock(const std::array<uint8_t, 16>& secret, uint8_t me = 2) : fSecret(secret), fMe(me), fGcm(hash("fortuan phone key").data()), fVisit(draw()) {}
  static std::array<uint8_t, 16> fresh() { std::array<uint8_t, 16> s; fill(s.data(), 16); return s; }
  std::string code() const { return b64url(fSecret.data(), 16); }               // behind the # of the address
  std::string room() const { return b64url(hash("fortuan phone room").data(), 16); }  // what the server calls the two
  Bytes close(uint8_t kind, const void* body, size_t n) {
    Bytes p(10 + n), o(12);
    p[0] = fMe, put(&p[1], fVisit), put(&p[5], fSent++), p[9] = kind;
    if (n) std::memcpy(&p[10], body, n);
    fill(o.data(), 12);
    const Bytes c = fGcm.seal(o.data(), p);
    o.insert(o.end(), c.begin(), c.end());
    return o;
  }
  // false = not from the other side, or an old one played again. A phone that opens the page anew begins a new visit.
  bool open(const uint8_t* b, size_t n, Parcel* out) {
    Bytes p;
    if (n < 38 || !fGcm.open(b, b + 12, n - 12, &p) || p[0] == fMe) return false;
    const uint32_t visit = get(&p[1]), number = get(&p[5]);
    if (visit != fFrom || !fAny) {
      for (uint32_t v : fPast) if (v == visit) return false;
      if (fAny) fPast.push_back(fFrom);
      fFrom = visit, fAny = true;
    } else if (number <= fGot) return false;
    fGot = number;
    out->kind = p[9];
    out->body.assign(p.begin() + 10, p.end());
    return true;
  }

 private:
  static void fill(uint8_t* p, size_t n) { std::random_device d; for (size_t i = 0; i < n; ++i) p[i] = (uint8_t)d(); }
  static uint32_t draw() { uint8_t b[4]; fill(b, 4); return get(b); }
  static void put(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> 8 * i); }
  static uint32_t get(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
  std::array<uint8_t, 32> hash(const char* word) const {
    fm::Sha256 s;
    std::array<uint8_t, 32> o;
    s.update(word, std::strlen(word));
    s.update(fSecret.data(), fSecret.size());
    s.digest(o.data());
    return o;
  }
  std::array<uint8_t, 16> fSecret;
  uint8_t fMe;
  Gcm fGcm;
  uint32_t fVisit, fSent = 0, fFrom = 0, fGot = 0;
  bool fAny = false;
  std::vector<uint32_t> fPast;
};

}  // namespace fn::phone
