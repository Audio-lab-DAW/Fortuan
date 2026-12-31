// SPDX-License-Identifier: GPL-3.0-or-later
#include "files/improve.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace fn::files {
namespace fs = std::filesystem;
using frame::Json;

namespace {
const char* const kSliders[] = {"improve.clarity", "improve.sharpen", "improve.air", "improve.texture", "improve.warmth", "improve.crunch"};
// the ids of al::dsp::kDetailPresets, in their order (settings_schema.cpp lists them)
const char* const kPresets[] = {"polish", "mp3", "crisp", "inner", "glass", "overgrown", "crunch"};

double number(const frame::Prefs& p, const char* id, double def) {
  const Json v = p.get(id);
  if (v.type == Json::Num) return v.num();
  const std::string s = v.str();
  char* e = nullptr;
  const double d = std::strtod(s.c_str(), &e);
  return e && e != s.c_str() ? d : def;
}
std::string kHz(int rate) {
  char b[24];
  if (rate % 1000 == 0) std::snprintf(b, sizeof b, "%dk", rate / 1000);
  else std::snprintf(b, sizeof b, "%.1fk", rate / 1000.0);
  return b;
}
}  // namespace

ImproveSettings ImproveSettings::fromPrefs(const frame::Prefs& p) {
  ImproveSettings s;
  const std::string rate = p.text("improve.rate");
  if (!rate.empty()) s.rate = rate;
  al::dsp::HqPreset f;
  if (al::dsp::hqPresetById(p.text("improve.filter"), f)) s.filter = f;
  double* into[] = {&s.detail.clarity, &s.detail.sharpen, &s.detail.air, &s.detail.texture, &s.detail.warmth, &s.detail.crunch};
  for (int i = 0; i < 6; ++i) *into[i] = std::clamp(number(p, kSliders[i], 0) / 100.0, 0.0, 3.0);
  s.bits = (int)number(p, "improve.bits", 24);
  s.format = p.text("improve.format") == "flac" ? Format::Flac : Format::Wav;
  if (s.format == Format::Flac) s.bits = std::min(s.bits, 24);
  const std::string d = p.text("improve.dither");
  if (!d.empty()) s.dither = d;
  return s;
}

int ImproveSettings::targetRate(int from) const {
  long long to = from;
  if (rate == "x2") to = 2LL * from;
  else if (rate == "x4") to = 4LL * from;
  else if (rate != "keep") to = std::atoll(rate.c_str());
  if (to <= 0) to = from;
  // FLAC files above 192 kHz are not readable everywhere
  return (int)std::min<long long>(to, format == Format::Flac ? std::max(from, 192000) : 768000);
}

void applyDetailPreset(frame::Prefs& p, const std::string& id) {
  if (id == "off") {
    for (const char* k : kSliders) p.set(k, Json(0.0));
    return;
  }
  for (int i = 0; i < al::dsp::kDetailPresetCount && i < 7; ++i)
    if (id == kPresets[i]) {
      const al::dsp::DetailSettings& d = al::dsp::kDetailPresets[i].set;
      const double v[] = {d.clarity, d.sharpen, d.air, d.texture, d.warmth, d.crunch};
      for (int k = 0; k < 6; ++k) p.set(kSliders[k], Json(std::round(v[k] * 100)));
    }
}

bool improvePcm(Pcm& pcm, const ImproveSettings& s, std::string& note, std::string& err, const std::function<bool(double)>& progress) {
  note.clear();
  err.clear();
  const int from = (int)std::lround(pcm.sr), to = s.targetRate(from);
  const int ch = pcm.channels();
  if (!pcm.frames()) { err = "the file holds no sound"; return false; }
  if (to == from && !s.detailOn()) { err = "nothing to do: pick a higher sample rate or some detail"; return false; }
  if ((double)pcm.frames() * to / from > (double)0x1fffffff) { err = "the file is too long for this sample rate"; return false; }
  const double split = to != from ? (s.detailOn() ? 0.5 : 0.95) : 0.0;  // how far the bar is when the rate is done
  auto say = [&](double v) { return !progress || progress(v); };
  if (to != from) {
    al::dsp::HqConverter conv(from, to, s.filter);
    const size_t m = conv.frames(pcm.frames());
    std::vector<float>* chans[] = {&pcm.L, &pcm.R};
    for (int c = 0; c < ch; ++c) {
      std::vector<float> out(m);
      if (!conv.convert(chans[c]->data(), chans[c]->size(), 1, out.data(), 1, [&](double v) { return say(split * (c + v) / ch); })) return false;
      chans[c]->swap(out);
    }
    pcm.sr = to;
    pcm.loop.reset();  // its cut points count in samples of the old rate
    note = kHz(from) + " to " + kHz(to) + " (" + al::dsp::hqPresetInfo(s.filter).name + ")";
  }
  if (s.detailOn()) {
    const float* in[2] = {pcm.L.data(), ch > 1 ? pcm.R.data() : nullptr};
    float* out[2] = {pcm.L.data(), ch > 1 ? pcm.R.data() : nullptr};
    al::dsp::DetailReport r;
    if (!al::dsp::processDetail(in, out, ch, pcm.frames(), pcm.sr, s.detail, &r,
                                [&](float v) { return say(split + (0.95 - split) * v); }))
      return false;
    note += std::string(note.empty() ? "" : ", ") + "detail added";
    if (s.detail.air > 0 && !r.airAdded) note += " (no room for new highs: pick a higher sample rate)";
  }
  if (s.bits < 32) {
    // a whole-number file clips above 0 dBFS; upsampling and new detail both raise peaks
    double peak = 0;
    for (const std::vector<float>* v : {&pcm.L, &pcm.R})
      for (float x : *v) peak = std::max(peak, (double)std::fabs(x));
    const double top = std::pow(10.0, -0.2 / 20);
    if (peak > top) {
      const float g = (float)(top / peak);
      for (std::vector<float>* v : {&pcm.L, &pcm.R})
        for (float& x : *v) x *= g;
      char b[64];
      std::snprintf(b, sizeof b, ", turned down %.1f dB so it does not clip", 20 * std::log10(peak / top));
      note += b;
    }
  }
  return say(0.97);
}

bool improveFile(const std::string& in, std::string& out, const ImproveSettings& s, std::string& note, std::string& err,
                 const std::function<bool(double)>& progress) {
  Pcm pcm;
  if (!readAudio(in, pcm, err)) return false;
  const int from = (int)std::lround(pcm.sr);
  if (!improvePcm(pcm, s, note, err, progress)) return false;
  WriteOpts wo;
  wo.format = s.format;
  wo.bits = s.bits;
  wo.dither = s.dither != "off";
  wo.shape = shapeFor(s.dither, s.format, s.bits);
  if (out.empty()) out = improvedName(in, s, from);
  if (!writeAudio(out, pcm, wo, err)) return false;
  if (progress) progress(1);
  return true;
}

std::string improvedName(const std::string& in, const ImproveSettings& s, int fromRate) {
  const fs::path p(in);
  const std::string tag = s.targetRate(fromRate) != fromRate ? kHz(s.targetRate(fromRate)) : "detail";
  const std::string stem = p.stem().string() + " (" + tag + ")", ext = formatExt(s.format);
  fs::path out = p.parent_path() / (stem + ext);
  std::error_code ec;
  for (int n = 2; fs::exists(out, ec) && n < 1000; ++n) out = p.parent_path() / (stem + " " + std::to_string(n) + ext);
  return out.string();
}

void Improver::start(const std::string& in, const ImproveSettings& s) {
  stop();
  fDone = false;
  fCancel = false;
  fAt = 0;
  fOk = false;
  fNote.clear();
  fThread = std::thread([this, in, s] {
    std::string out, note, err;
    bool ok = false;
    auto run = [&] {
      return improveFile(in, out, s, note, err, [this](double v) {
        fAt = v;
        return !fCancel.load();
      });
    };
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)   // the browser build has none
    try {
      ok = run();
    } catch (const std::exception&) {
      err = "not enough memory for a file this long";
    }
#else
    ok = run();
#endif
    fOk = ok;
    fNote = ok ? "Made " + fs::path(out).filename().string() + ": " + note : fCancel.load() ? "Cancelled" : "It did not work: " + err;
    fDone = true;
  });
}

void Improver::stop() {
  fCancel = true;
  if (fThread.joinable()) fThread.join();
}

}  // namespace fn::files
