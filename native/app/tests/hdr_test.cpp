// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: HDR light (core/ui/hdr.h). The plan, that nothing changes where HDR is off or nothing shines, that lit
// things really pass white in a float picture, and that Windows' linear picture gets the system's white. No window.
#include <cmath>
#include <cstdio>

#include "core/ui/hdr.h"
#include "core/ui/view.h"
#include "include/core/SkSurface.h"
#include "platform/fontmgr.h"
#include "platform/platform.h"

using namespace fn::ui;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++fails; } } while (0)

static SkColor4f pixel(SkSurface* s) {  // as stored: the surface's own colour space, 16-bit float read back as float
  float v[4] = {};
  const SkImageInfo ii = SkImageInfo::Make(1, 1, kRGBA_F32_SkColorType, kPremul_SkAlphaType, s->imageInfo().refColorSpace());
  s->readPixels(SkPixmap(ii, v, 16), 0, 0);
  return {v[0], v[1], v[2], v[3]};
}

namespace {
struct Screen : fn::Host {
  sk_sp<SkFontMgr> fm = fn::makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return "hdr-out"; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};
struct Lit : View {  // white on the left, lit white on the right
  void paint(SkCanvas* c, const Ctx&) override {
    SkPaint p;
    p.setColor(SK_ColorWHITE);
    c->drawRect(SkRect::MakeWH(8, 16), p);
    c->drawRect(SkRect::MakeXYWH(8, 0, 8, 16), shinePaint(SK_ColorWHITE, Shine::Clip));
  }
};
float redAt(SkSurface* s, int x) {
  float v[4] = {};
  s->readPixels(SkPixmap(SkImageInfo::Make(1, 1, kRGBA_F32_SkColorType, kPremul_SkAlphaType, s->imageInfo().refColorSpace()), v, 16), x, 8);
  return v[0];
}
// the window keeps its picture in a surface of its own: the light must get through it, and go again when HDR does
void window() {
  Screen screen;
  const fn::TextKit text(screen.fm);
  Window w(screen, text);
  auto root = std::make_unique<Lit>();
  Lit* lit = root.get();
  w.setRoot(std::move(root));
  const auto srgb = SkColorSpace::MakeSRGB();
  auto f16 = SkSurfaces::Raster(SkImageInfo::Make(16, 16, kRGBA_F16_SkColorType, kPremul_SkAlphaType, srgb));
  auto scrgb = SkSurfaces::Raster(SkImageInfo::Make(16, 16, kRGBA_F16_SkColorType, kPremul_SkAlphaType, linearScaled(2.5f)));
  auto n32 = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(16, 16, srgb));
  hdr = {true, 2.5f, 1};
  w.draw(f16->getCanvas(), 16, 16, 1, 1);
  CHECK(std::fabs(redAt(f16.get(), 2) - 1) < 0.01f);
  CHECK(redAt(f16.get(), 12) > 1.4f);
  hdr = {true, 2.5f, 2.5f};  // Windows
  lit->invalidate();
  w.draw(scrgb->getCanvas(), 16, 16, 1, 2);
  CHECK(std::fabs(redAt(scrgb.get(), 2) - 2.5f) < 0.02f);
  CHECK(std::fabs(redAt(scrgb.get(), 12) - 6.25f) < 0.06f);
  hdr = {};
  w.invalidateAll();
  w.draw(n32->getCanvas(), 16, 16, 1, 3);
  CHECK(std::fabs(redAt(n32.get(), 2) - 1) < 0.01f && std::fabs(redAt(n32.get(), 12) - 1) < 0.01f);
}
}  // namespace

int main() {
  // the plan: only on a screen with room, never while saving or after the guard
  CHECK(!hdrPlan({1.0f, 1}, HdrPick::Normal, false, false).on);
  CHECK(!hdrPlan({1.2f, 1}, HdrPick::Normal, false, false).on);
  CHECK(!hdrPlan({5.0f, 1}, HdrPick::Off, false, false).on);
  CHECK(!hdrPlan({5.0f, 1}, HdrPick::Normal, true, false).on);
  CHECK(!hdrPlan({5.0f, 1}, HdrPick::Normal, false, true).on);
  CHECK(hdrPlan({5.0f, 2.5f}, HdrPick::Normal, false, false) == (HdrOut{true, 2.5f, 2.5f}));
  CHECK(hdrPlan({2.0f, 1}, HdrPick::Strong, false, false).peak == 2.0f);  // never more than the screen has
  CHECK(hdrPlan({16.0f, 1}, HdrPick::Strong, false, false).peak == 4.0f);
  CHECK(hdrPickOf("on") == HdrPick::Normal && hdrPickOf("soft") == HdrPick::Soft && hdrPickOf("off") == HdrPick::Off);

  // the guard
  HdrGuard fine, slow;
  for (int i = 0; i < HdrGuard::kFrames; ++i) { fine.feed(2, 4.17); slow.feed(3.6, 4.17); }
  CHECK(!fine.slow());
  CHECK(slow.slow());
  CHECK(!HdrGuard().feed(-1, 16));

  // off: exactly the colour given
  hdr = {};
  CHECK(shine(0xff4cc9f0, Shine::Clip) == SkColor4f::FromColor(0xff4cc9f0));

  hdr = {true, 2.5f, 1};
  CHECK(shine(0xffffffff, Shine::Clip, 0) == SkColor4f::FromColor(0xffffffff));  // a standing playhead
  const SkColor4f w = shine(0xffffffff, Shine::Clip);
  CHECK(w.fR > 1.4f && w.fR < 1.6f);  // 2.5 times the light = 1.49 encoded
  CHECK(shine(0xff000000, Shine::Clip).fR == 0);

  // in a float picture the light passes white; in an 8-bit one it stops there
  const auto srgb = SkColorSpace::MakeSRGB();
  auto f16 = SkSurfaces::Raster(SkImageInfo::Make(1, 1, kRGBA_F16_SkColorType, kPremul_SkAlphaType, srgb));
  auto n32 = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1, 1, srgb));
  for (SkSurface* s : {f16.get(), n32.get()}) s->getCanvas()->drawRect(SkRect::MakeWH(1, 1), shinePaint(0xffffffff, Shine::Clip));
  CHECK(std::fabs(pixel(f16.get()).fR - w.fR) < 0.01f);
  CHECK(pixel(n32.get()).fR <= 1.0f);

  // every ordinary colour is the same in the float picture as in the 8-bit one, blended ones too
  int worst = 0;
  for (int v = 0; v < 256; v += 5) {
    SkPaint p;
    p.setColor(SkColorSetARGB(137, v, 255 - v, (v * 7) & 255));
    for (SkSurface* s : {f16.get(), n32.get()}) {
      s->getCanvas()->clear(0xff23262d);
      s->getCanvas()->drawRect(SkRect::MakeWH(1, 1), p);
    }
    const SkColor4f a = pixel(f16.get()), b = pixel(n32.get());
    for (float d : {a.fR - b.fR, a.fG - b.fG, a.fB - b.fB}) worst = std::max(worst, (int)std::lround(std::fabs(d) * 255));
  }
  std::printf("float picture against 8-bit: at most %d of 255\n", worst);
  CHECK(worst <= 1);

  // Windows: a linear picture with 80 nits = 1; the system's white at 200 nits is 2.5 there, and a picture drawn in gets it
  CHECK(pictureInfo(f16->getCanvas(), {1, 1}, srgb).colorType() == kRGBA_F16_SkColorType);
  CHECK(pictureInfo(n32->getCanvas(), {1, 1}, srgb).colorType() == kN32_SkColorType);
  auto scrgb = SkSurfaces::Raster(SkImageInfo::Make(1, 1, kRGBA_F16_SkColorType, kPremul_SkAlphaType, linearScaled(2.5f)));
  f16->getCanvas()->clear(SK_ColorWHITE);
  f16->draw(scrgb->getCanvas(), 0, 0);
  CHECK(std::fabs(pixel(scrgb.get()).fR - 2.5f) < 0.01f);
  CHECK(std::fabs(pixel(scrgb.get()).fG - 2.5f) < 0.01f);
  f16->getCanvas()->drawRect(SkRect::MakeWH(1, 1), shinePaint(0xffffffff, Shine::Clip));
  f16->draw(scrgb->getCanvas(), 0, 0);
  CHECK(std::fabs(pixel(scrgb.get()).fR - 6.25f) < 0.05f);  // 2.5 times white = 500 nits

  window();

  std::printf(fails ? "hdr: %d FAILED\n" : "hdr: ok\n", fails);
  return fails ? 1 : 0;
}
