// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the square code a phone scans (room correction's microphone, the phone as a controller).
#pragma once
#if !defined(__EMSCRIPTEN__)  // the web preview has no network of its own, so no phone either
#include <string>

#include "../third_party/qrcodegen/qrcodegen.hpp"
#include "arrange/draw_util.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"
#define FN_PHONE_CODE 1

namespace fn::ui {

// the code a phone scans: black on white in every theme, with the white rim cameras need
class CodeView : public View {
 public:
  static constexpr float kSide = 232;
  explicit CodeView(const std::string& s) : fQ(qrcodegen::QrCode::encodeText(s.c_str(), qrcodegen::QrCode::Ecc::MEDIUM)) { width(kSide).height(kSide); }
  std::string describe() const override { return "code for phone"; }
  void paint(SkCanvas* c, const Ctx&) override {
    const SkRect b = bounds();
    const int n = fQ.getSize();
    const float u = kSide / (n + 8);
    c->drawRect(b, fillP(SK_ColorWHITE));
    SkPathBuilder p;
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) if (fQ.getModule(x, y)) p.addRect(SkRect::MakeXYWH(b.left() + (x + 4) * u, b.top() + (y + 4) * u, u, u));
    SkPaint k = fillP(SK_ColorBLACK);
    k.setAntiAlias(false);
    c->drawPath(p.detach(), k);
  }

 private:
  qrcodegen::QrCode fQ;
};

}  // namespace fn::ui
#endif
