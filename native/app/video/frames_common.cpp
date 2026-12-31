// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: see frames.h and frames_in.h.
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "video/frames_in.h"

namespace fn::video {

const std::vector<std::string>& videoEndings() {
#if defined(__APPLE__)
  static const std::vector<std::string> v = {"mp4", "mov", "m4v", "qt", "mpg", "mpeg", "ts", "mts", "m2ts", "avi", "3gp", "mkv", "webm", "mxf"};
#else
  static const std::vector<std::string> v = {"mp4", "mov", "m4v", "mkv", "webm", "avi", "mxf", "mpg", "mpeg", "ts", "mts", "m2ts", "wmv", "3gp", "qt"};
#endif
  return v;
}

bool isVideoFile(const std::string& path) {
  const size_t dot = path.find_last_of("./\\");
  if (dot == std::string::npos || path[dot] != '.') return false;
  std::string e = path.substr(dot + 1);
  for (auto& c : e) c = (char)std::tolower((unsigned char)c);
  const auto& v = videoEndings();
  return std::find(v.begin(), v.end(), e) != v.end();
}

#ifdef __EMSCRIPTEN__
std::unique_ptr<Source> openVideo(const std::string&, std::string& err, const std::atomic<bool>*) {
  err = "No video in browser preview";
  return nullptr;
}
#endif

double exactRate(double fps) {
  if (!(fps > 0) || fps > 1000) return 0;
  for (double c : {24000 / 1001., 24., 25., 30000 / 1001., 30., 48000 / 1001., 48., 50., 60000 / 1001., 60., 12., 12.5, 15., 100., 120000 / 1001., 120.})
    if (std::fabs(fps / c - 1) < 2e-4) return c;
  return fps;
}

void fitInto(int w, int h, int maxW, int maxH, int& ow, int& oh) {
  const double k = std::min({1., (double)std::max(1, maxW) / w, (double)std::max(1, maxH) / h});
  ow = std::clamp((int)std::lround(w * k), 1, std::max(1, std::min(w, maxW)));
  oh = std::clamp((int)std::lround(h * k), 1, std::max(1, std::min(h, maxH)));
}

std::string codecName(const std::string& f) {
  static const struct { const char *cc, *name; } k[] = {
      {"avc1", "H.264"}, {"avc3", "H.264"}, {"H264", "H.264"}, {"h264", "H.264"}, {"hvc1", "H.265"}, {"hev1", "H.265"}, {"HEVC", "H.265"}, {"hevc", "H.265"},
      {"apco", "ProRes 422 Proxy"}, {"apcs", "ProRes 422 LT"}, {"apcn", "ProRes 422"}, {"apch", "ProRes 422 HQ"}, {"ap4h", "ProRes 4444"},
      {"ap4x", "ProRes 4444 XQ"}, {"aprn", "ProRes RAW"}, {"aprh", "ProRes RAW HQ"}, {"prores", "ProRes"}, {"AVdn", "DNxHD"}, {"AVdh", "DNxHR"},
      {"dnxhd", "DNxHD"}, {"jpeg", "Motion JPEG"}, {"MJPG", "Motion JPEG"}, {"mjpeg", "Motion JPEG"}, {"mjpa", "Motion JPEG"}, {"mp4v", "MPEG-4"},
      {"MP4V", "MPEG-4"}, {"mpeg4", "MPEG-4"}, {"mpeg2video", "MPEG-2"}, {"mpeg1video", "MPEG-1"}, {"MPG2", "MPEG-2"}, {"vp08", "VP8"}, {"VP80", "VP8"},
      {"vp8", "VP8"}, {"vp09", "VP9"}, {"VP90", "VP9"}, {"vp9", "VP9"}, {"av01", "AV1"}, {"AV01", "AV1"}, {"av1", "AV1"}, {"wmv3", "WMV"},
      {"WMV3", "WMV"}, {"WVC1", "WMV"}, {"vc1", "WMV"}, {"cfhd", "CineForm"}, {"CFHD", "CineForm"}, {"rawvideo", "Uncompressed"}};
  for (auto& e : k) if (f == e.cc) return e.name;
  return "";
}

double timecodeSeconds(int64_t n, int q, bool drop) {
  if (q <= 0 || n < 0) return -1;
  if (drop && q % 30 == 0) {  // two labels (four at 60) are left out every minute but the tenth
    const int64_t d = q / 15, ten = (int64_t)q * 600 - 9 * d, one = (int64_t)q * 60 - d;
    const int64_t t = n / ten, m = n % ten;
    n += 9 * d * t + (m >= d ? d * ((m - d) / one) : 0);
  }
  return (double)n / q;
}

namespace {
uint32_t b32(const char* p) { const auto* u = (const uint8_t*)p; return (uint32_t)u[0] << 24 | (uint32_t)u[1] << 16 | (uint32_t)u[2] << 8 | u[3]; }
uint64_t b64(const char* p) { return (uint64_t)b32(p) << 32 | b32(p + 4); }

struct Atom {
  const char *p = nullptr, *e = nullptr;
  explicit operator bool() const { return p; }
  size_t size() const { return (size_t)(e - p); }
  // each(type, inside) for the atoms in it; true = enough
  template <class F> void each(F f) const {
    for (const char* a = p; a && e - a >= 8;) {
      uint64_t n = b32(a);
      size_t head = 8;
      if (n == 1 && e - a >= 16) { n = b64(a + 8); head = 16; }
      if (n == 0) n = (uint64_t)(e - a);
      if (n < head || n > (uint64_t)(e - a)) return;
      if (f(a + 4, Atom{a + head, a + n})) return;
      a += n;
    }
  }
  Atom in(const char* type) const {
    Atom r;
    each([&](const char* t, Atom x) { if (std::memcmp(t, type, 4)) return false; r = x; return true; });
    return r;
  }
};
}  // namespace

MovFacts movFacts(const std::string& path) {
  MovFacts out;
  std::ifstream f(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
  if (!f) return out;
  f.seekg(0, std::ios::end);
  const uint64_t size = (uint64_t)f.tellg();
  std::string moov;
  for (uint64_t at = 0; at + 8 <= size;) {
    char h[16] = {};
    f.clear();
    f.seekg((std::streamoff)at);
    f.read(h, 16);
    if (f.gcount() < 8) return out;
    uint64_t n = b32(h), head = 8;
    if (n == 1) { n = b64(h + 8); head = 16; }
    if (n == 0) n = size - at;
    if (n < head || n > size - at) return out;
    if (!std::memcmp(h + 4, "moov", 4)) {
      if (n > ((uint64_t)256 << 20)) return out;
      moov.resize((size_t)(n - head));
      f.clear();
      f.seekg((std::streamoff)(at + head));
      f.read(moov.data(), (std::streamsize)moov.size());
      if ((size_t)f.gcount() != moov.size()) return out;
      break;
    }
    at += n;
  }
  if (moov.empty()) return out;
  const Atom all{moov.data(), moov.data() + moov.size()};
  double scale = 0;
  if (const Atom m = all.in("mvhd"); m && m.size() >= 32) scale = b32(m.p + (m.p[0] == 1 ? 20 : 12));
  all.each([&](const char* t, Atom trak) {
    if (std::memcmp(t, "trak", 4)) return false;
    const Atom mdia = trak.in("mdia"), hdlr = mdia.in("hdlr");
    if (!hdlr || hdlr.size() < 12) return false;
    const bool pic = !std::memcmp(hdlr.p + 8, "vide", 4) && out.dur < 0 && scale > 0, snd = !std::memcmp(hdlr.p + 8, "soun", 4);
    if (pic || snd) {
      MovFacts::Edit ed;
      const Atom l = trak.in("edts").in("elst"), md = mdia.in("mdhd");
      const double own = md && md.size() >= 24 ? b32(md.p + (md.p[0] == 1 ? 20 : 12)) : 0;
      if (l && l.size() >= 8 && scale > 0 && own > 0) {
        const bool v1 = l.p[0] == 1;
        const size_t one = v1 ? 20 : 12;
        for (size_t i = 0, n = b32(l.p + 4); i < n && 8 + (i + 1) * one <= l.size(); ++i) {
          const char* q = l.p + 8 + i * one;
          const double len = v1 ? (double)b64(q) : (double)b32(q);
          const int64_t from = v1 ? (int64_t)b64(q + 8) : (int32_t)b32(q + 4);
          if (from < 0) { ed.wait += len / scale; continue; }
          ed.skip = (double)from / own;
          break;
        }
      }
      if (snd) out.sounds.push_back(ed);
      else out.picture = ed;
    }
    if (pic) {
      const Atom k = trak.in("tkhd");
      if (k && k.size() >= 36) out.dur = (k.p[0] == 1 ? (double)b64(k.p + 28) : (double)b32(k.p + 20)) / scale;
    }
    if (!std::memcmp(hdlr.p + 8, "tmcd", 4) && out.tc < 0) {
      const Atom stbl = mdia.in("minf").in("stbl"), stsd = stbl.in("stsd"), o32 = stbl.in("stco"), o64 = stbl.in("co64");
      if (!stsd || stsd.size() < 8 + 34 || std::memcmp(stsd.p + 12, "tmcd", 4)) return false;
      const uint32_t flags = b32(stsd.p + 8 + 20);
      const int quanta = (uint8_t)stsd.p[8 + 32];
      uint64_t at = 0;
      if (o32 && o32.size() >= 12) at = b32(o32.p + 8);
      else if (o64 && o64.size() >= 16) at = b64(o64.p + 8);
      char n[4] = {};
      f.clear();
      f.seekg((std::streamoff)at);
      if (at && f.read(n, 4)) out.tc = timecodeSeconds(b32(n), quanta, flags & 1);
    }
    return false;
  });
  return out;
}

void takeBgra(const uint8_t* top, ptrdiff_t stride, int w, int h, int turns, int ow, int oh, Frame& out) {
  turns &= 3;
  out.w = ow;
  out.h = oh;
  out.rgba.resize((size_t)ow * oh * 4);
  const int tw = turns & 1 ? oh : ow, th = turns & 1 ? ow : oh;
  // where the pixel (x, y) before turning goes: first + x * dx + y * dy
  ptrdiff_t first = 0, dx = 4, dy = (ptrdiff_t)ow * 4;
  if (turns == 1) { first = (ptrdiff_t)(ow - 1) * 4; dx = (ptrdiff_t)ow * 4; dy = -4; }
  if (turns == 2) { first = ((ptrdiff_t)ow * oh - 1) * 4; dx = -4; dy = -(ptrdiff_t)ow * 4; }
  if (turns == 3) { first = (ptrdiff_t)(oh - 1) * ow * 4; dx = -(ptrdiff_t)ow * 4; dy = 4; }
  uint8_t* const o = out.rgba.data() + first;
  if (tw == w && th == h) {
    for (int y = 0; y < h; ++y) {
      const uint8_t* s = top + y * stride;
      uint8_t* d = o + y * dy;
      for (int x = 0; x < w; ++x, s += 4, d += dx) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255; }
    }
    return;
  }
  // each pixel is the mean of the ones it stands for
  std::vector<uint32_t> sum((size_t)tw * 3);
  std::vector<int> xs((size_t)tw + 1);
  for (int x = 0; x <= tw; ++x) xs[x] = (int)((int64_t)x * w / tw);
  for (int y = 0; y < th; ++y) {
    const int y0 = std::min((int)((int64_t)y * h / th), h - 1), y1 = std::max(y0 + 1, (int)((int64_t)(y + 1) * h / th));
    std::fill(sum.begin(), sum.end(), 0u);
    for (int sy = y0; sy < y1; ++sy) {
      const uint8_t* s = top + sy * stride;
      for (int x = 0; x < tw; ++x) {
        const int x0 = std::min(xs[x], w - 1), x1 = std::max(x0 + 1, xs[x + 1]);
        uint32_t b = 0, g = 0, r = 0;
        for (int sx = x0; sx < x1; ++sx) { b += s[sx * 4]; g += s[sx * 4 + 1]; r += s[sx * 4 + 2]; }
        sum[x * 3] += r;
        sum[x * 3 + 1] += g;
        sum[x * 3 + 2] += b;
      }
    }
    uint8_t* d = o + y * dy;
    for (int x = 0; x < tw; ++x, d += dx) {
      const uint32_t n = (uint32_t)(y1 - y0) * (uint32_t)std::max(1, xs[x + 1] - xs[x]);
      for (int c = 0; c < 3; ++c) d[c] = (uint8_t)((sum[x * 3 + c] + n / 2) / n);
      d[3] = 255;
    }
  }
}

void Laid::expect(double seconds) {
  if (rate > 0 && seconds > 0 && seconds < 48 * 3600) L.reserve((size_t)(seconds * rate) + 4096);
}

void Laid::add(const float* p, size_t n, int ch, double at) {
  if (!n || ch < 1 || rate <= 0) return;
  const int64_t want = std::llround(at * rate);
  // pieces that follow each other stay together; a real gap (10 ms) becomes silence, what lies before the picture goes
  if (!fAny || std::llabs(want - (int64_t)fAt) > (int64_t)(rate * 0.01)) {
    if (want < 0) {
      const size_t cut = (size_t)std::min<int64_t>(-want, (int64_t)n);
      p += cut * ch;
      n -= cut;
      fAt = 0;
      if (!n) return;
    } else {
      if (at > 48 * 3600) return;
      fAt = (size_t)want;
    }
    fAny = true;
  }
  const size_t end = fAt + n;
  if (L.size() < end) L.resize(end, 0.f);
  if (ch > 1) {
    if (R.capacity() < L.capacity()) R.reserve(L.capacity());
    if (R.size() < end) R.resize(end, 0.f);
  }
  for (size_t i = 0; i < n; ++i, p += ch) {
    float l = p[0], r = ch > 1 ? p[1] : 0.f;
    if (ch == 4) { l += p[2] * 0.7071f; r += p[3] * 0.7071f; }
    else if (ch > 2) {  // the order of WAVE files: L R C (LFE) Ls Rs. Speech sits in the centre
      l += p[2] * 0.7071f;
      r += p[2] * 0.7071f;
      const int s = ch >= 6 ? 4 : 3;
      if (ch >= 5) { l += p[s] * 0.7071f; r += p[s + 1] * 0.7071f; }
    }
    L[fAt + i] = l;
    if (ch > 1) R[fAt + i] = r;
  }
  fAt = end;
}

}  // namespace fn::video
