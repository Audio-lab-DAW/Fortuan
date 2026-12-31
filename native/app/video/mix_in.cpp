// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see mix_in.h. A .mov or .mp4 is a tree of boxes: [size][name][...]. 'moov' says for every track where its
// pieces (chunks) lie in the file. Here every piece of the picture (and of its time code track) is copied into a new 'mdat',
// half a second of sound between them each time, and 'moov' is written again with the new places.
#include "video/mix_in.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fn::video {
namespace fs = std::filesystem;
namespace {

using Bytes = std::vector<uint8_t>;
uint32_t r32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint64_t r64(const uint8_t* p) { return uint64_t(r32(p)) << 32 | r32(p + 4); }
void w16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }
void w32(Bytes& b, uint32_t v) { w16(b, v >> 16); w16(b, v & 0xffff); }
void w64(Bytes& b, uint64_t v) { w32(b, uint32_t(v >> 32)); w32(b, uint32_t(v)); }
void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (24 - 8 * i)); }
bool named(const uint8_t* p, const char* n) { return std::memcmp(p, n, 4) == 0; }
void add(Bytes& b, const Bytes& x) { b.insert(b.end(), x.begin(), x.end()); }
Bytes box(const char* n, const Bytes& in) {
  Bytes b;
  b.reserve(in.size() + 8);
  w32(b, uint32_t(in.size() + 8));
  b.insert(b.end(), n, n + 4);
  add(b, in);
  return b;
}
Bytes full(const char* n, uint32_t flags, const Bytes& in) {
  Bytes b;
  w32(b, flags);
  add(b, in);
  return box(n, b);
}

struct Box { size_t at = 0, size = 0, head = 8; };  // within a buffer
std::vector<std::pair<std::string, Box>> inside(const Bytes& b, size_t from, size_t to) {
  std::vector<std::pair<std::string, Box>> r;
  while (from + 8 <= to) {
    uint64_t n = r32(&b[from]);
    size_t head = 8;
    if (n == 1 && from + 16 <= to) { n = r64(&b[from + 8]); head = 16; }
    if (n == 0) n = to - from;
    if (n < head || n > to - from) break;
    r.push_back({std::string((const char*)&b[from + 4], 4), {from, (size_t)n, head}});
    from += (size_t)n;
  }
  return r;
}
const Box* find(std::vector<std::pair<std::string, Box>>&&, const char*) = delete;  // it points into the list
const Box* find(const std::vector<std::pair<std::string, Box>>& L, const char* n) {
  for (const auto& [k, v] : L) if (k == n) return &v;
  return nullptr;
}
std::vector<std::pair<std::string, Box>> inside(const Bytes& b, const Box& x) { return inside(b, x.at + x.head, x.at + x.size); }

struct Piece { double t = 0; uint64_t at = 0, size = 0; };
struct Track {
  Box trak;
  std::vector<Piece> pieces;
  std::vector<uint64_t> now;  // where they lie in the new file
};

struct Film {
  std::ifstream f;
  uint64_t size = 0;
  Bytes moov;
  std::vector<Track> keep;
  double secs = 0;            // the movie's length
  uint32_t scale = 600, next = 2;
};

bool readTrack(const Bytes& b, const Box& trak, uint64_t fileSize, Track& T, bool& picture, std::string& err) {
  const auto t = inside(b, trak);
  const Box* mdia = find(t, "mdia");
  if (!mdia) return false;
  const auto m = inside(b, *mdia);
  const Box *hdlr = find(m, "hdlr"), *mdhd = find(m, "mdhd"), *minf = find(m, "minf");
  if (!hdlr || !mdhd || !minf || hdlr->size < 20 || mdhd->size < 32) return false;
  const uint8_t* kind = &b[hdlr->at + 16];
  picture = named(kind, "vide");
  if (!picture && !named(kind, "tmcd")) return false;
  const uint8_t* h = &b[mdhd->at + 8];
  const double scale = std::max(1u, r32(h + (h[0] == 1 ? 20 : 12)));
  const auto in = inside(b, *minf);
  const Box* stbl = find(in, "stbl");
  if (!stbl) return false;
  const auto s = inside(b, *stbl);
  const Box *stsd = find(s, "stsd"), *stts = find(s, "stts"), *stsc = find(s, "stsc"), *stsz = find(s, "stsz"), *stco = find(s, "stco"), *co64 = find(s, "co64");
  if (!stsd || !stts || !stsc || !stsz || (!stco && !co64)) { err = "this film keeps its picture in a way that cannot be copied"; return false; }
  if (stsd->size >= 24 && named(&b[stsd->at + 20], "encv")) { err = "this film is copy protected"; return false; }
  auto list = [&](const Box& x, size_t head, size_t each, uint32_t& n) -> const uint8_t* {  // its entries, checked against its size
    if (x.size < head) { n = 0; return nullptr; }
    n = r32(&b[x.at + head - 4]);
    n = (uint32_t)std::min<uint64_t>(n, (x.size - head) / each);
    return &b[x.at] + head;
  };
  const Box& co = stco ? *stco : *co64;
  uint32_t nc, ns, nt, nz = 0;
  const uint8_t *C = list(co, 16, stco ? 4 : 8, nc), *S = list(*stsc, 16, 12, ns), *D = list(*stts, 16, 8, nt);
  if (stsz->size < 20) return false;
  const uint32_t one = r32(&b[stsz->at + 12]);
  const uint8_t* Z = nullptr;
  if (one) nz = r32(&b[stsz->at + 16]); else Z = list(*stsz, 20, 4, nz);
  size_t sample = 0, si = 0, ti = 0;
  uint32_t left = nt ? r32(D) : 0;
  double t0 = 0;
  T.trak = trak;
  for (uint32_t c = 0; c < nc; ++c) {
    while (si + 1 < ns && r32(S + 12 * (si + 1)) <= c + 1) ++si;
    const uint32_t per = ns ? r32(S + 12 * si + 4) : 0;
    Piece p;
    p.t = t0 / scale;
    p.at = stco ? r32(C + 4 * (size_t)c) : r64(C + 8 * (size_t)c);
    for (uint32_t k = 0; k < per && sample < nz; ++k, ++sample) {
      p.size += one ? one : r32(Z + 4 * sample);
      while (!left && ti + 1 < nt) left = r32(D + 8 * ++ti);
      if (left) { t0 += r32(D + 8 * ti + 4); --left; }
    }
    if (p.at > fileSize || p.size > fileSize - p.at) { err = "this film is not complete"; return false; }
    T.pieces.push_back(p);
  }
  return !T.pieces.empty();
}

bool open(const std::string& path, Film& F, std::string& err) {
  std::error_code ec;
  const fs::path p = fs::u8path(path);
  F.size = fs::file_size(p, ec);
  F.f.open(p, std::ios::binary);
  if (ec || !F.f) { err = "the film is not where it was"; return false; }
  err = "only MP4 and MOV films can take the mix";
  uint8_t h[16];
  for (uint64_t at = 0; at + 8 <= F.size;) {
    F.f.seekg((std::streamoff)at);
    if (!F.f.read((char*)h, 8)) break;
    uint64_t n = r32(h);
    size_t head = 8;
    if (n == 1) { if (!F.f.read((char*)h + 8, 8)) break; n = r64(h + 8); head = 16; }
    if (n == 0) n = F.size - at;
    if (n < head || n > F.size - at) break;
    if (at == 0 && !named(h + 4, "ftyp") && !named(h + 4, "moov") && !named(h + 4, "mdat") && !named(h + 4, "free") && !named(h + 4, "wide") && !named(h + 4, "skip")) return false;
    if (named(h + 4, "moof")) { err = "this film was saved in pieces (for streaming): save it as a normal MP4 first"; return false; }
    if (named(h + 4, "moov") && F.moov.empty()) {
      if (n > (512u << 20)) return false;
      F.moov.resize((size_t)n);
      F.f.seekg((std::streamoff)at);
      if (!F.f.read((char*)F.moov.data(), (std::streamsize)n)) return false;
      if (head == 16) return false;  // nobody writes one that big
    }
    at += n;
  }
  F.f.clear();
  if (F.moov.empty()) return false;
  const auto top = inside(F.moov, 8, F.moov.size());
  const Box* mvhd = find(top, "mvhd");
  if (find(top, "cmov") || !mvhd || mvhd->size < 108) { err = "this film keeps its picture in a way that cannot be copied"; return false; }
  if (find(top, "mvex")) { err = "this film was saved in pieces (for streaming): save it as a normal MP4 first"; return false; }
  const uint8_t* m = &F.moov[mvhd->at + 8];
  F.scale = std::max(1u, r32(m + (m[0] == 1 ? 20 : 12)));
  F.secs = (m[0] == 1 && mvhd->size >= 120 ? (double)r64(m + 24) : (double)r32(m + 16)) / F.scale;
  F.next = std::max(1u, r32(&F.moov[mvhd->at + mvhd->size - 4]));
  bool any = false;
  std::string why;
  double pic = 0;
  for (const auto& [k, x] : top) {
    if (k != "trak") continue;
    Track T;
    bool picture = false;
    if (!readTrack(F.moov, x, F.size, T, picture, why)) { if (picture && !why.empty()) { err = why; return false; } continue; }
    const auto in = inside(F.moov, x);
    const Box* tkhd = find(in, "tkhd");
    if (picture && tkhd && tkhd->size >= 92) {
      const uint8_t* q = &F.moov[tkhd->at + 8];
      pic = std::max(pic, (q[0] == 1 && tkhd->size >= 104 ? (double)r64(q + 28) : (double)r32(q + 20)) / F.scale);
    }
    any = any || picture;
    F.keep.push_back(std::move(T));
  }
  if (!any) { err = "there is no picture in this film"; return false; }
  if (pic > 0) F.secs = pic;  // the old sound may have been longer
  err.clear();
  return true;
}

struct Wav {
  std::ifstream f;
  int ch = 2, bits = 24;
  uint32_t rate = 48000;
  uint64_t at = 0, frames = 0;
};
bool openWav(const std::string& path, Wav& W, std::string& err) {
  err = "the mix could not be read";
  W.f.open(fs::u8path(path), std::ios::binary);
  uint8_t h[40];
  if (!W.f || !W.f.read((char*)h, 12) || std::memcmp(h, "RIFF", 4) || std::memcmp(h + 8, "WAVE", 4)) return false;
  auto l32 = [](const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; };
  bool fmt = false;
  while (W.f.read((char*)h, 8)) {
    const uint32_t n = l32(h + 4);
    const std::streamoff in = W.f.tellg();
    if (named(h, "fmt ") && n >= 16) {
      if (!W.f.read((char*)h, std::min<uint32_t>(n, 40))) return false;
      const int tag = h[0] | h[1] << 8, real = tag == 0xfffe && n >= 26 ? h[24] | h[25] << 8 : tag;
      W.ch = h[2];
      W.rate = l32(h + 4);
      W.bits = h[14];
      fmt = real == 1 && (W.bits == 16 || W.bits == 24) && (W.ch == 1 || W.ch == 2) && W.rate >= 8000;
    } else if (named(h, "data")) {
      if (!fmt) return false;
      std::error_code ec;
      const uint64_t all = fs::file_size(fs::u8path(path), ec);
      W.at = (uint64_t)in;
      W.frames = std::min<uint64_t>(n == 0xffffffffu ? ~0ull : n, all - W.at) / (uint64_t)(W.ch * W.bits / 8);
      err.clear();
      return true;
    }
    W.f.clear();
    W.f.seekg(in + (std::streamoff)(n + (n & 1)));
  }
  return false;
}

Bytes matrix() { Bytes b; for (uint32_t v : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) w32(b, v); return b; }

// the sound's own track: uncompressed, `piece` frames in every chunk
Bytes soundTrack(uint32_t id, uint32_t scale, const Wav& W, uint64_t frames, uint32_t piece, const std::vector<uint64_t>& at) {
  Bytes tkhd;
  w64(tkhd, 0); w32(tkhd, id); w32(tkhd, 0);
  w32(tkhd, (uint32_t)std::llround((double)frames / W.rate * scale));
  w64(tkhd, 0); w32(tkhd, 0); w16(tkhd, 0x100); w16(tkhd, 0);
  add(tkhd, matrix());
  w64(tkhd, 0);
  Bytes mdhd;
  w64(mdhd, 0); w32(mdhd, W.rate); w32(mdhd, (uint32_t)frames); w16(mdhd, 0x55c4); w16(mdhd, 0);  // no language
  auto hdlr = [](const char* a, const char* b2) {
    Bytes h;
    h.insert(h.end(), a, a + 4); h.insert(h.end(), b2, b2 + 4);
    w64(h, 0); w32(h, 0); h.push_back(0);
    return full("hdlr", 0, h);
  };
  Bytes sd;
  w32(sd, 0); w16(sd, 0); w16(sd, 1);                     // reserved, the data reference
  w16(sd, 1); w16(sd, 0); w32(sd, 0);                     // version 1: the sizes of a sample are said below
  w16(sd, (uint32_t)W.ch); w16(sd, 16); w16(sd, 0); w16(sd, 0); w32(sd, W.rate << 16);
  w32(sd, 1); w32(sd, (uint32_t)W.bits / 8); w32(sd, uint32_t(W.bits / 8 * W.ch)); w32(sd, 2);
  Bytes stsd, stts, stsc, stsz, co;
  w32(stsd, 1); add(stsd, box(W.bits == 24 ? "in24" : "twos", sd));
  w32(stts, 1); w32(stts, (uint32_t)frames); w32(stts, 1);
  const uint32_t last = (uint32_t)(frames - (uint64_t)piece * (at.size() - 1));
  if (at.size() > 1 && last != piece) { w32(stsc, 2); for (uint32_t v : {1u, piece, 1u, (uint32_t)at.size(), last, 1u}) w32(stsc, v); }
  else { w32(stsc, 1); for (uint32_t v : {1u, last, 1u}) w32(stsc, v); }
  w32(stsz, uint32_t(W.bits / 8 * W.ch)); w32(stsz, (uint32_t)frames);
  w32(co, (uint32_t)at.size());
  for (uint64_t a : at) w64(co, a);
  Bytes stbl;
  for (const Bytes& x : {full("stsd", 0, stsd), full("stts", 0, stts), full("stsc", 0, stsc), full("stsz", 0, stsz), full("co64", 0, co)}) add(stbl, x);
  Bytes dref;
  w32(dref, 1); add(dref, full("alis", 1, {}));
  Bytes sm;
  w32(sm, 0);
  Bytes minf;
  for (const Bytes& x : {full("smhd", 0, sm), hdlr("dhlr", "alis"), box("dinf", full("dref", 0, dref)), box("stbl", stbl)}) add(minf, x);
  Bytes mdia;
  for (const Bytes& x : {full("mdhd", 0, mdhd), hdlr("mhlr", "soun"), box("minf", minf)}) add(mdia, x);
  Bytes trak = full("tkhd", 0xf, tkhd);
  add(trak, box("mdia", mdia));
  return box("trak", trak);
}

// a box as it was, with the new places of the pieces and without ties to tracks that did not come along
Bytes again(const Bytes& b, const Box& x, const std::string& n, const Track& T) {
  if (n == "stco" || n == "co64") {
    Bytes c;
    w32(c, (uint32_t)T.now.size());
    for (uint64_t a : T.now) w64(c, a);
    return full("co64", 0, c);
  }
  const bool into = n == "trak" || n == "mdia" || n == "minf" || n == "stbl" || n == "tref";
  if (!into) return Bytes(b.begin() + (long)x.at, b.begin() + (long)(x.at + x.size));
  Bytes in;
  for (const auto& [k, y] : inside(b, x)) if (n != "tref" || k == "tmcd") add(in, again(b, y, k, T));
  return n == "tref" && in.empty() ? Bytes{} : box(n.c_str(), in);
}

}  // namespace

bool canTakeMix(const std::string& film, std::string* why) {
  Film F;
  std::string err;
  const bool ok = open(film, F, err);
  if (why) *why = err;
  return ok;
}

bool mixIntoFilm(const std::string& film, const std::string& wav, const std::string& outPath, std::string& err, std::atomic<float>* progress, const std::atomic<bool>* stop) {
  Film F;
  Wav W;
  if (!open(film, F, err) || !openWav(wav, W, err)) return false;
  std::error_code ec;
  const fs::path to = fs::u8path(outPath), part = fs::u8path(outPath + ".part");
  if (fs::equivalent(fs::u8path(film), to, ec)) { err = "choose another name: this is the film itself"; return false; }
  const uint64_t frames = (uint64_t)std::llround(F.secs * W.rate);
  const uint32_t piece = W.rate / 2;
  if (!frames || frames > 0xffffffffull) { err = "the film is too long"; return false; }
  std::ofstream o(part, std::ios::binary | std::ios::trunc);
  if (!o) { err = "nothing can be written there"; return false; }
  auto fail = [&](const char* why) { err = why; o.close(); fs::remove(part, ec); return false; };
  Bytes head;
  { Bytes t; for (const char* s : {"qt  "}) t.insert(t.end(), s, s + 4); w32(t, 0x200); for (const char* s : {"qt  "}) t.insert(t.end(), s, s + 4); add(head, box("ftyp", t)); }
  const uint64_t mdat = head.size();
  w32(head, 1); head.insert(head.end(), {'m', 'd', 'a', 't'}); w64(head, 0);  // its size comes last
  o.write((const char*)head.data(), (std::streamsize)head.size());
  uint64_t pos = head.size(), total = 1, copied = 0;
  for (const Track& t : F.keep) for (const Piece& p : t.pieces) total += p.size;

  // the sound, half a second at a time, high byte first
  std::vector<uint64_t> soundAt;
  const size_t width = (size_t)(W.bits / 8), frame = width * (size_t)W.ch;
  Bytes buf;
  auto sound = [&]() {
    const uint64_t from = (uint64_t)soundAt.size() * piece, n = std::min<uint64_t>(piece, frames - from);
    buf.assign((size_t)n * frame, 0);
    if (from < W.frames) {
      W.f.clear();
      W.f.seekg((std::streamoff)(W.at + from * frame));
      if (!W.f.read((char*)buf.data(), (std::streamsize)(std::min(n, W.frames - from) * frame))) return false;
      for (size_t i = 0; i + width <= buf.size(); i += width) std::swap(buf[i], buf[i + width - 1]);
    }
    soundAt.push_back(pos);
    pos += buf.size();
    return !!o.write((const char*)buf.data(), (std::streamsize)buf.size());
  };
  std::vector<size_t> next(F.keep.size(), 0);
  Bytes copy(1 << 20);
  for (;;) {
    int k = -1;
    for (size_t i = 0; i < F.keep.size(); ++i)
      if (next[i] < F.keep[i].pieces.size() && (k < 0 || F.keep[i].pieces[next[i]].t < F.keep[(size_t)k].pieces[next[(size_t)k]].t)) k = (int)i;
    const double t = k >= 0 ? F.keep[(size_t)k].pieces[next[(size_t)k]].t : 1e300;
    while ((uint64_t)soundAt.size() * piece < frames && (double)soundAt.size() * 0.5 <= t + 1e-9) if (!sound()) return fail("the disk is full");
    if (k < 0) break;
    const Piece& p = F.keep[(size_t)k].pieces[next[(size_t)k]++];
    F.keep[(size_t)k].now.push_back(pos);
    F.f.seekg((std::streamoff)p.at);
    for (uint64_t left = p.size; left;) {
      if (stop && *stop) return fail("");
      const size_t n = (size_t)std::min<uint64_t>(left, copy.size());
      if (!F.f.read((char*)copy.data(), (std::streamsize)n)) return fail("the film could not be read to its end");
      if (!o.write((const char*)copy.data(), (std::streamsize)n)) return fail("the disk is full");
      left -= n;
      pos += n;
      copied += n;
      if (progress) *progress = (float)((double)copied / (double)total);
    }
  }
  const uint64_t end = pos;
  Bytes moov;
  size_t kept = 0;
  for (const auto& [n, x] : inside(F.moov, 8, F.moov.size())) {
    if (n == "trak") {
      if (kept < F.keep.size() && F.keep[kept].trak.at == x.at) { add(moov, again(F.moov, x, n, F.keep[kept])); ++kept; }
      continue;
    }
    if (n != "mvhd" && n != "udta" && n != "meta") continue;
    Bytes b = again(F.moov, x, n, {});
    if (n == "mvhd") {
      const uint32_t len = (uint32_t)std::llround(F.secs * F.scale);
      if (b[8] == 1 && b.size() >= 120) { put32(&b[32], 0); put32(&b[36], len); } else put32(&b[24], len);
      put32(&b[b.size() - 4], F.next + 1);
    }
    add(moov, b);
  }
  add(moov, soundTrack(F.next, F.scale, W, frames, piece, soundAt));
  moov = box("moov", moov);
  o.write((const char*)moov.data(), (std::streamsize)moov.size());
  Bytes size;
  w64(size, end - mdat);
  o.seekp((std::streamoff)mdat + 8);
  o.write((const char*)size.data(), 8);
  o.close();
  if (!o) { fs::remove(part, ec); err = "the disk is full"; return false; }
  fs::rename(part, to, ec);
  if (ec) { fs::remove(to, ec); fs::rename(part, to, ec); }
  if (ec) { fs::remove(part, ec); err = "nothing can be written there"; return false; }
  if (progress) *progress = 1;
  return true;
}

}  // namespace fn::video
