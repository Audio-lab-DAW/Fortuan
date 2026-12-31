// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// WAV files over 4 GB. A WAV says its sizes in 32 bits; past that it is an RF64 file (EBU Tech 3306): the same file with
// "RF64" for "RIFF" and the real sizes in a "ds64" chunk that comes first. A take is written before anybody knows how long it
// gets, so it keeps room for that chunk from its start (a "JUNK" chunk, which every reader skips) and turns into RF64 in place.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace al::wav64 {
inline constexpr uint64_t kMost = 0xffffffffull;
inline constexpr size_t kPlain = 44, kRoom = 80;   // the header without and with the room for the large sizes

// fseek and ftell count in a long, which ends at 2 GB on Windows
inline bool seek(FILE* f, uint64_t at) {
#ifdef _WIN32
    return _fseeki64(f, (long long)at, SEEK_SET) == 0;
#else
    return fseeko(f, (off_t)at, SEEK_SET) == 0;
#endif
}
inline uint64_t size(FILE* f) {   // leaves the file at its end
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END)) return 0;
    const long long n = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END)) return 0;
    const off_t n = ftello(f);
#endif
    return n > 0 ? (uint64_t)n : 0;
}

inline void put(uint8_t* p, uint64_t v, int n) { for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }
inline uint64_t get(const uint8_t* p, int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v |= (uint64_t)p[i] << (8 * i); return v; }

// The header of a 32-bit float file into h; how many bytes it takes: 80 with room (a take), else 44, or 80 when it is too long.
inline size_t head(uint8_t (&h)[kRoom], uint32_t sr, uint32_t ch, uint64_t frames, bool room) {
    const uint64_t data = frames * ch * 4;
    if (data + kRoom > kMost) room = true;
    const size_t n = room ? kRoom : kPlain; const uint64_t riff = data + n - 8; const bool big = riff > kMost;
    memset(h, 0, sizeof h);
    memcpy(h, big ? "RF64" : "RIFF", 4); put(h + 4, big ? kMost : riff, 4); memcpy(h + 8, "WAVE", 4);
    uint8_t* p = h + 12;
    if (room) {
        memcpy(p, big ? "ds64" : "JUNK", 4); put(p + 4, 28, 4);
        if (big) { put(p + 8, riff, 8); put(p + 16, data, 8); put(p + 24, frames, 8); }
        p += 36;
    }
    memcpy(p, "fmt ", 4); put(p + 4, 16, 4); put(p + 8, 3, 2); put(p + 10, ch, 2); put(p + 12, sr, 4); put(p + 16, (uint64_t)sr * ch * 4, 4); put(p + 20, ch * 4, 2); put(p + 22, 32, 2);
    memcpy(p + 24, "data", 4); put(p + 28, big ? kMost : data, 4);
    return n;
}

struct Info { int fmt = 0, ch = 0, bits = 0; uint32_t sr = 0; uint64_t at = 0, len = 0; };   // len: as the file says, never more than there is

inline bool isWav(const uint8_t* h) { return (!memcmp(h, "RIFF", 4) || !memcmp(h, "RF64", 4)) && !memcmp(h + 8, "WAVE", 4); }

// Where the sound lies. read(at, to, n): n bytes from `at`, false when they are not all there. nullptr = found, else what is wrong
template <class Read> const char* find(Read&& read, uint64_t bytes, Info& o) {
    uint8_t h[40];
    if (bytes < 12 || !read((uint64_t)0, h, (size_t)12) || !isWav(h)) return "not a WAV file";
    const bool big = !memcmp(h, "RF64", 4); uint64_t real = 0, at = 12;
    while (at + 8 <= bytes && read(at, h, (size_t)8)) {
        uint64_t len = get(h + 4, 4); const uint64_t body = at + 8, left = bytes - body;
        if (!memcmp(h, "data", 4)) {
            if (big && len == kMost) len = real;
            o.at = body; o.len = std::min(len, left);
            return o.fmt ? nullptr : "the WAV file has no format";
        }
        if (len > left) break;   // a chunk that runs past the end
        if (big && !memcmp(h, "ds64", 4) && len >= 16) { if (!read(body, h, (size_t)16)) break; real = get(h + 8, 8); }
        else if (!memcmp(h, "fmt ", 4)) {
            if (len < 16) return "the WAV file's format chunk is too short";
            if (!read(body, h, (size_t)std::min<uint64_t>(len, 40))) break;
            o.fmt = (int)get(h, 2); o.ch = (int)get(h + 2, 2); o.sr = (uint32_t)get(h + 4, 4); o.bits = (int)get(h + 14, 2);
            if (o.fmt == 0xFFFE && len >= 26) o.fmt = (int)get(h + 24, 2);
        }
        at = body + len + (len & 1);
    }
    return "no data in WAV file";
}
inline const char* find(FILE* f, Info& o) {   // the file is at the sound afterwards
    const uint64_t n = size(f);
    const char* e = find([f](uint64_t at, uint8_t* to, size_t k) { return seek(f, at) && fread(to, 1, k, f) == k; }, n, o);
    return e ? e : seek(f, o.at) ? nullptr : "short WAV file";
}
}  // namespace al::wav64
