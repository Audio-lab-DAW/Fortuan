// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#include "core/ui/hdr.h"

#include <algorithm>
#include <cmath>

#include "include/core/SkColorSpace.h"
#include "modules/skcms/skcms.h"

namespace fn::ui {
namespace {

float toLinear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float toEncoded(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }

float share(Shine s) {
  switch (s) {
    case Shine::Playhead: return 0.6f;
    case Shine::Peak: return 0.7f;
    case Shine::Beat: return 0.7f;
    case Shine::Clip: return 1;
  }
  return 0;
}

}  // namespace

HdrPick hdrPickOf(const std::string& v) {
  return v == "off" ? HdrPick::Off : v == "soft" ? HdrPick::Soft : v == "strong" ? HdrPick::Strong : HdrPick::Normal;
}

HdrOut hdrPlan(const ScreenLight& s, HdrPick pick, bool saving, bool slow) {
  constexpr float kLeast = 1.3f;  // less room than this cannot be seen and is not worth a float picture
  HdrOut o;
  if (pick == HdrPick::Off || saving || slow || !(s.headroom >= kLeast)) return o;
  const float most = pick == HdrPick::Soft ? 1.6f : pick == HdrPick::Strong ? 4.f : 2.5f;
  o.on = true;
  o.peak = std::min(s.headroom, most);
  o.white = s.white > 0 ? s.white : 1;
  return o;
}

bool HdrGuard::feed(double gpuMs, double periodMs) {
  if (fSlow || gpuMs < 0 || !(periodMs > 0)) return fSlow;
  fGpu += gpuMs;
  fPeriod += periodMs;
  if (++fN < kFrames) return false;
  fSlow = fGpu > fPeriod * kShare;
  fGpu = fPeriod = 0;
  fN = 0;
  return fSlow;
}

SkColor4f shine(SkColor c, Shine s, float amount) {
  SkColor4f f = SkColor4f::FromColor(c);
  if (!hdr.on) return f;
  const float boost = 1 + (hdr.peak - 1) * share(s) * std::clamp(amount, 0.f, 1.f);
  if (boost <= 1) return f;
  f.fR = toEncoded(toLinear(f.fR) * boost);
  f.fG = toEncoded(toLinear(f.fG) * boost);
  f.fB = toEncoded(toLinear(f.fB) * boost);
  return f;
}

SkPaint shinePaint(SkColor c, Shine s, float amount) {
  SkPaint p;
  p.setColor4f(shine(c, s, amount), nullptr);
  return p;
}

SkImageInfo pictureInfo(const SkCanvas* c, SkISize size, sk_sp<SkColorSpace> cs) {
  const SkColorType t = c->imageInfo().colorType() == kRGBA_F16_SkColorType ? kRGBA_F16_SkColorType : kN32_SkColorType;
  return SkImageInfo::Make(size, t, kPremul_SkAlphaType, std::move(cs));
}

sk_sp<SkColorSpace> linearScaled(float white) {
  skcms_Matrix3x3 m = SkNamedGamut::kSRGB;
  for (auto& row : m.vals)
    for (float& v : row) v /= white > 0 ? white : 1;
  return SkColorSpace::MakeRGB(SkNamedTransferFn::kLinear, m);
}

}  // namespace fn::ui
