// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "loops/rex.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#if !defined(__EMSCRIPTEN__)  // the library throws, which the web build can't
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsubobject-linkage"
#endif
// the library hands out single slices only, each stretched for a player; the recording itself is inside, so its source is compiled here
#include "../../third_party/velociloops/velociloops.cpp"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#endif

namespace fn::loops {

bool isRex(const std::string& b) {
  if (b.size() < 12) return false;
  if (!b.compare(0, 4, "CAT ")) return !b.compare(8, 4, "REX2");
  if (b.compare(0, 4, "FORM") || b.compare(8, 4, "AIFF")) return false;
  auto be = [&](size_t at) { uint32_t v = 0; for (int i = 0; i < 4; ++i) v = v << 8 | (uint8_t)b[at + i]; return v; };
  for (size_t at = 12; at + 12 <= b.size();) {  // the old kinds are AIFF files with a note of the program's own
    if (!b.compare(at, 4, "APPL") && (!b.compare(at + 8, 4, "REX ") || !b.compare(at + 8, 4, "ReCy"))) return true;
    at += 8 + (size_t)be(at + 4) + (be(at + 4) & 1);
  }
  return false;
}

#if defined(__EMSCRIPTEN__)
bool readRex(const std::string&, std::vector<float>&, std::vector<float>&, double&, LoopInfo& info, std::string& err) {
  info = LoopInfo();
  err = "REX files open in the app, not in the browser";
  return false;
}
#else
bool readRex(const std::string& bytes, std::vector<float>& L, std::vector<float>& R, double& sr, LoopInfo& info, std::string& err) {
  info = LoopInfo();
  L.clear();
  R.clear();
  VLError e = VL_OK;
  const VLFile f = vl_open_from_memory(bytes.data(), bytes.size(), &e);
  if (!f) {
    err = e == VL_ERROR_FILE_TOO_NEW ? "this REX file is too new" : "the REX file could not be read";
    return false;
  }
  const auto& m = f->impl;
  const size_t ch = m.info.channels == 2 ? 2 : 1, all = std::min<size_t>(m.totalFrames, m.pcm.size() / ch);
  const double rate = m.info.sample_rate, beats = m.info.ppq_length / (double)VLFileImpl::kREXPPQ, bpm = m.info.original_tempo / 1000.;
  const size_t a = m.loopStart < all ? m.loopStart : 0;
  size_t b = m.loopEnd > a && m.loopEnd <= all ? m.loopEnd : all;
  // old files hold some silence behind the loop: their tempo says where it ends
  if (beats > 0 && bpm > 0 && rate > 0) {
    const double n = beats * 60 / bpm * rate;
    if (n > 1 && n < (double)(b - a)) b = a + (size_t)std::llround(n);
  }
  if (!(rate > 0) || b <= a) {
    vl_close(f);
    return err = "the REX file has no sound", false;
  }
  sr = rate;
  const size_t n = b - a;
  // what sounds: all of it, or the slices alone where the file says so (muted, or cut short by its gate)
  bool someSound = false;
  for (auto& s : m.slices) someSound |= s.state != kSliceMuted;
  std::vector<float> on;
  if (someSound) {
    on.assign(n, 0.f);
    const size_t fade = std::max<size_t>(1, (size_t)(rate * .002));
    for (size_t i = 0; i < m.slices.size(); ++i) {
      const auto& s = m.slices[i];
      if (s.state == kSliceMuted) continue;
      const size_t from = std::max<size_t>(s.sample_start, a), to = std::min<size_t>((size_t)s.sample_start + s.sample_length, b);
      for (size_t k = from; k < to; ++k) on[k - a] = 1.f;
      // a gated slice ends softly; one that runs into the next is left alone
      const bool open = to < b && (i + 1 >= m.slices.size() || m.slices[i + 1].state == kSliceMuted || m.slices[i + 1].sample_start > to + 1);
      if (open && to > from) for (size_t k = 0; k < std::min(fade, to - from); ++k) on[to - 1 - k - a] = (float)k / (float)fade;
    }
    // before the first slice, and gaps of a few samples between two slices, belong to the recording
    if (!m.slices.empty() && m.slices[0].state != kSliceMuted) for (size_t k = 0; k < n && on[k] == 0.f && k + a < m.slices[0].sample_start; ++k) on[k] = 1.f;
  }
  const float gain = (float)m.processingGain / 1200.f;
  L.resize(n);
  if (ch == 2) R.resize(n);
  for (size_t i = 0; i < n; ++i) {
    const float g = on.empty() ? gain : gain * on[i];
    L[i] = pcmToFloat(m.pcm[(a + i) * ch], m.info.bit_depth) * g;
    if (ch == 2) R[i] = pcmToFloat(m.pcm[(a + i) * ch + 1], m.info.bit_depth) * g;
  }
  if (beats > 0) info.beats = beats, info.bpm = beats * 60 * rate / (double)n;
  info.num = m.info.time_sig_num;
  info.den = m.info.time_sig_den;
  for (auto& s : m.slices)
    if (s.sample_start > a && s.sample_start < b) info.cuts.push_back((double)(s.sample_start - a) / rate);
  std::sort(info.cuts.begin(), info.cuts.end());
  info.cuts.erase(std::unique(info.cuts.begin(), info.cuts.end()), info.cuts.end());
  vl_close(f);
  return true;
}
#endif

}  // namespace fn::loops
