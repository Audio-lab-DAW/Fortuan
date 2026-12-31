// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "loops/loop_info.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace fn::loops {
namespace {
constexpr size_t kMostCuts = 1024;
constexpr uint64_t kMostChunk = 1 << 22;  // descriptions are small; a bigger one is damaged

uint64_t be(const uint8_t* p, int n) { uint64_t v = 0; for (int i = 0; i < n; ++i) v = v << 8 | p[i]; return v; }
uint32_t le32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
float leFloat(const uint8_t* p) { const uint32_t u = le32(p); float f; std::memcpy(&f, &u, 4); return f; }
double beDouble(const uint8_t* p) { const uint64_t u = be(p, 8); double d; std::memcpy(&d, &u, 8); return d; }
double ext80(const uint8_t* p) { return std::ldexp((double)be(p + 2, 8), (((p[0] & 0x7f) << 8) | p[1]) - 16383 - 63); }

struct Chunk {
  std::string id;
  uint64_t at = 0, len = 0;
};
using Bytes = std::vector<uint8_t>;

struct File {
  const ReadAt& read;
  uint64_t size;
  Bytes get(const Chunk& c, size_t least) const {
    Bytes b;
    if (c.len < least || c.len > kMostChunk || c.at > size || c.len > size - c.at) return b;
    b.resize((size_t)c.len);
    if (!read(c.at, b.data(), b.size())) b.clear();
    return b;
  }
};

bool sane(double bpm) { return std::isfinite(bpm) && bpm >= 20 && bpm <= 999; }

// the tempo from the beats and the length, which is exact; else the tempo that is written down
void settle(LoopInfo& o, double secs, double written) {
  if (o.oneShot) { o.beats = o.bpm = 0; return; }
  if (o.beats > 0 && secs > 0 && sane(o.beats * 60 / secs)) {
    o.bpm = o.beats * 60 / secs;
    // a tail after the last beat: the written tempo is the right one
    if (sane(written) && std::fabs(o.bpm / written - 1) > 0.02) { o.bpm = written; o.beats = secs * written / 60; }
  } else if (sane(written)) {
    o.bpm = written;
    o.beats = secs * written / 60;
  } else o.beats = 0;
}

void tidyCuts(LoopInfo& o, double secs) {
  auto& c = o.cuts;
  std::sort(c.begin(), c.end());
  std::vector<double> v;
  for (double s : c) if (s > 0.002 && s < secs - 0.002 && (v.empty() || s - v.back() > 0.002) && v.size() < kMostCuts) v.push_back(s);
  c = std::move(v);
}

LoopInfo wav(const File& f, const std::vector<Chunk>& chunks) {
  LoopInfo o;
  double sr = 0, secs = 0, written = 0, block = 0;
  bool acid = false;
  double loopA = 0, loopB = 0;
  std::vector<double> marks;
  for (const Chunk& c : chunks) {
    if (c.id == "fmt ") {
      if (const Bytes b = f.get(c, 16); !b.empty()) { sr = le32(b.data() + 4); block = le16(b.data() + 12); }
    } else if (c.id == "data") {
      if (sr > 0 && block > 0) secs = (double)std::min(c.len, f.size - c.at) / block / sr;
    } else if (c.id == "acid") {
      const Bytes b = f.get(c, 24);
      if (b.empty()) continue;
      const uint32_t flags = le32(b.data());
      acid = true;
      o.oneShot = flags & 1;
      if (flags & 2) o.root = le16(b.data() + 4) % 12;
      o.beats = le32(b.data() + 12);
      o.den = le16(b.data() + 16);
      o.num = le16(b.data() + 18);
      written = leFloat(b.data() + 20);
    } else if (c.id == "smpl") {
      const Bytes b = f.get(c, 36);
      if (b.empty()) continue;
      if (const uint32_t k = le32(b.data() + 12); k > 0 && k < 128) o.key = (int)k;
      if (le32(b.data() + 28) > 0 && b.size() >= 60) { loopA = le32(b.data() + 44); loopB = (double)le32(b.data() + 48) + 1; }
    } else if (c.id == "cue ") {
      const Bytes b = f.get(c, 4);
      for (size_t i = 0, n = b.empty() ? 0 : le32(b.data()); i < n && 4 + (i + 1) * 24 <= b.size(); ++i) marks.push_back(le32(b.data() + 4 + i * 24 + 20));
    }
  }
  if (sr > 0) for (double m : marks) o.cuts.push_back(m / sr);
  if (sr > 0 && loopB > loopA + 1 && loopB / sr <= secs + 1e-6) { o.loopA = loopA / sr; o.loopB = loopB / sr; }
  if (acid) settle(o, secs, o.beats > 0 ? written : 0);  // some programs write a tempo and no beats into every file
  tidyCuts(o, secs);
  return o;
}

LoopInfo aiff(const File& f, const std::vector<Chunk>& chunks) {
  LoopInfo o;
  double sr = 0, secs = 0;
  bool loop = false;
  std::vector<double> marks;
  for (const Chunk& c : chunks) {
    if (c.id == "COMM") {
      if (const Bytes b = f.get(c, 18); !b.empty()) { sr = ext80(b.data() + 8); if (sr > 0) secs = (double)be(b.data() + 2, 4) / sr; }
    } else if (c.id == "basc") {
      const Bytes b = f.get(c, 20);
      if (b.empty()) continue;
      loop = true;
      o.beats = (double)be(b.data() + 4, 4);
      if (const int note = (int)be(b.data() + 8, 2); note > 0 && note < 128) o.root = note % 12;
      const int scale = (int)be(b.data() + 10, 2);
      o.minor = scale == 1 ? 1 : scale == 2 ? 0 : -1;
      if (scale == 3) o.root = -1;  // neither: drums
      o.num = (int)be(b.data() + 12, 2);
      o.den = (int)be(b.data() + 14, 2);
      const int kind = b.size() >= 18 ? (int)be(b.data() + 16, 2) : 0;
      o.oneShot = o.beats <= 0 || kind == 2;
      if (o.den > 0) o.beats *= 4.0 / o.den;  // counted in the signature's own beats
    } else if (c.id == "MARK") {
      const Bytes b = f.get(c, 2);
      size_t at = 2;
      for (size_t i = 0, n = b.empty() ? 0 : (size_t)be(b.data(), 2); i < n && at + 7 <= b.size(); ++i) {
        marks.push_back((double)be(b.data() + at + 2, 4));
        const size_t name = 1 + b[at + 6];
        at += 6 + name + (name & 1);
      }
    }
  }
  if (sr > 0) for (double m : marks) o.cuts.push_back(m / sr);
  if (loop) settle(o, secs, 0);
  tidyCuts(o, secs);
  return o;
}

constexpr uint8_t kLoopUuid[16] = {0x29, 0x81, 0x92, 0x73, 0xb5, 0xbf, 0x4a, 0xef, 0xb7, 0x8d, 0x62, 0xd1, 0xef, 0x90, 0xbb, 0x2c};
constexpr uint8_t kBeatUuid[16] = {0x03, 0x52, 0x81, 0x1b, 0x9d, 0x5d, 0x42, 0xe1, 0x88, 0x2d, 0x6a, 0xf6, 0x1a, 0x6b, 0x33, 0x0c};

int pitchClass(const std::string& s) {
  static const int k[7] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
  if (s.empty() || s[0] < 'A' || s[0] > 'G') return -1;
  int p = k[s[0] - 'A'];
  if (s.size() > 1 && s[1] == '#') ++p;
  if (s.size() > 1 && s[1] == 'b') --p;
  return (p + 12) % 12;
}

LoopInfo caf(const File& f, const std::vector<Chunk>& chunks) {
  LoopInfo o;
  double sr = 0, perPacket = 0, bytesPerPacket = 0, frames = 0, data = 0;
  bool loop = false;
  std::vector<double> marks;
  for (const Chunk& c : chunks) {
    if (c.id == "desc") {
      if (const Bytes b = f.get(c, 32); !b.empty()) { sr = beDouble(b.data()); bytesPerPacket = (double)be(b.data() + 16, 4); perPacket = (double)be(b.data() + 20, 4); }
    } else if (c.id == "pakt") {
      if (const Bytes b = f.get(c, 24); !b.empty()) frames = (double)be(b.data() + 8, 8);
    } else if (c.id == "data") data = c.len > 4 ? (double)(c.len - 4) : 0;
    else if (c.id == "uuid") {
      const Bytes b = f.get(c, 20);
      if (b.empty()) continue;
      if (!std::memcmp(b.data(), kLoopUuid, 16)) {
        loop = true;
        size_t at = 20;
        auto word = [&] {
          std::string s;
          while (at < b.size() && b[at]) s += (char)b[at++];
          ++at;
          return s;
        };
        for (size_t i = 0, n = (size_t)be(b.data() + 16, 4); i < n && at < b.size(); ++i) {
          const std::string k = word(), v = word();
          if (k == "beat count") o.beats = std::atof(v.c_str());
          else if (k == "time signature") { if (std::sscanf(v.c_str(), "%d/%d", &o.num, &o.den) != 2) o.num = o.den = 0; }
          else if (k == "key signature") o.root = pitchClass(v);
          else if (k == "key type") o.minor = v == "minor" ? 1 : v == "major" ? 0 : -1;
        }
      } else if (b.size() >= 36 && !std::memcmp(b.data(), kBeatUuid, 16)) {  // where the sound may be stretched: its hits
        for (size_t i = 0, n = (size_t)be(b.data() + 32, 4); i < n && 36 + (i + 1) * 12 <= b.size(); ++i) marks.push_back((double)be(b.data() + 36 + i * 12 + 8, 4));
      }
    }
  }
  if (!(frames > 0) && bytesPerPacket > 0) frames = data / bytesPerPacket * perPacket;
  const double secs = sr > 0 ? frames / sr : 0;
  if (loop) {
    o.oneShot = !(o.beats > 0);
    settle(o, secs, 0);
  }
  if (sr > 0) for (double m : marks) o.cuts.push_back(m / sr);
  tidyCuts(o, secs);
  return o;
}
}  // namespace

LoopInfo readInfo(const ReadAt& read, uint64_t size) {
  uint8_t h[12];
  if (size < 12 || !read(0, h, 12)) return {};
  const bool isWav = !std::memcmp(h, "RIFF", 4) && !std::memcmp(h + 8, "WAVE", 4);
  const bool isAiff = !std::memcmp(h, "FORM", 4) && !std::memcmp(h + 8, "AIF", 3);
  const bool isCaf = !std::memcmp(h, "caff", 4);
  if (!isWav && !isAiff && !isCaf) return {};
  std::vector<Chunk> chunks;
  const size_t head = isCaf ? 12 : 8;
  for (uint64_t at = isCaf ? 8 : 12; at + head <= size && chunks.size() < 4096;) {
    uint8_t c[12];
    if (!read(at, c, head)) break;
    Chunk k;
    k.id.assign((const char*)c, 4);
    k.at = at + head;
    k.len = isCaf ? be(c + 4, 8) : isWav ? le32(c + 4) : be(c + 4, 4);
    if (k.len > size - k.at) k.len = size - k.at;  // the last one may run on to the end (CAF says -1)
    at = k.at + k.len + (isCaf ? 0 : (k.len & 1));
    chunks.push_back(std::move(k));
  }
  const File f{read, size};
  return isWav ? wav(f, chunks) : isAiff ? aiff(f, chunks) : caf(f, chunks);
}

LoopInfo infoOf(const std::string& b) {
  return readInfo([&](uint64_t at, void* to, size_t n) {
    if (at > b.size() || n > b.size() - at) return false;
    std::memcpy(to, b.data() + at, n);
    return true;
  }, b.size());
}

LoopInfo infoOfFile(const std::string& path) {
  const std::filesystem::path p(std::u8string(path.begin(), path.end()));
#ifdef _WIN32
  FILE* f = _wfopen(p.c_str(), L"rb");
#else
  FILE* f = std::fopen(path.c_str(), "rb");
#endif
  if (!f) return {};
  std::error_code ec;
  const uint64_t size = std::filesystem::file_size(p, ec);
  LoopInfo o;
  if (!ec && size < (1ull << 31)) o = readInfo([&](uint64_t at, void* to, size_t n) { return std::fseek(f, (long)at, SEEK_SET) == 0 && std::fread(to, 1, n, f) == n; }, size);
  std::fclose(f);
  return o;
}

}  // namespace fn::loops
