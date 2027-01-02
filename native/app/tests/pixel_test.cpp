// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: what moves keeps its pixels, and pictures stand on whole pixels (Ilja, 30 Dec 2026). Run at the sizes people
// use; writes the pictures it looked at to --out.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/sharp.h"
#include "core/ui/sharp_hand.h"
#include "frame/frame.h"
#include "frame/scale_lab.h"
#include "core/ui/menu_icons.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"

namespace fs = std::filesystem;
using namespace fn;

namespace {
struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void keepAwake(bool) override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return {}; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
};
}  // namespace
static int gBad = 0;
static void check(bool ok, const std::string& s) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", s.c_str()); gBad += !ok; }
static void png(SkSurface* s, const std::string& f) { SkPixmap pm; s->peekPixels(&pm); SkFILEWStream o(f.c_str()); SkPngEncoder::Encode(&o, pm, {}); }

static void glyphs(const std::string& out) {
  // left and right half of a picture that is the same on both sides, top and bottom of one that is the same up and down
  for (float z : {1.f, 1.25f, 1.5f, 1.85f, 2.f, 2.3f}) {
    int uneven = 0, grey = 0;
    std::string who;
    for (const char* n : {"plus", "minus", "grid", "target", "record", "fit", "window", "stop", "equals", "crop"}) {
      auto s = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(64, 64));
      s->getCanvas()->clear(SK_ColorBLACK);
      s->getCanvas()->scale(z, z);
      ui::drawGlyph(s->getCanvas(), ui::glyphNamed(n), {12.3f, 11.7f}, SK_ColorWHITE, 16);
      SkPixmap pm;
      s->peekPixels(&pm);
      int l = 64, r = -1;
      auto v = [&](int x, int y) { return (int)SkColorGetR(pm.getColor(x, y)); };
      for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) if (v(x, y) > 6) l = std::min(l, x), r = std::max(r, x);
      if (std::string(n) != "crop") {
        int off = 0;
        for (int y = 0; y < 64; ++y) for (int x = l; x <= r; ++x) off = std::max(off, std::abs(v(x, y) - v(l + r - x, y)));
        if (off > 40) ++uneven, who += std::string(" ") + n + "(" + std::to_string(off) + ")";
      }
      if (std::string(n) == "plus" || std::string(n) == "equals") {  // straight lines: the row through a line is full or empty
        for (int y = 0; y < 64; ++y) { const int m = v((l + r) / 2 - 3, y); if (m > 6 && m < 249) ++grey; }
      }
    }
    char b[120];
    std::snprintf(b, sizeof b, "pictures at %.0f %%: the same on both sides, straight lines without grey", z * 100);
    check(!uneven && !grey, b + (uneven || grey ? ":" + who + ", grey rows " + std::to_string(grey) : std::string()));
  }
  auto s = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1120, 420));
  s->getCanvas()->clear(0xff1b1e22);
  int row = 0;
  for (float z : {1.f, 1.25f, 1.5f, 1.85f, 2.f, 2.5f}) {
    s->getCanvas()->save();
    s->getCanvas()->translate(0, (float)row);
    s->getCanvas()->scale(z, z);
    float x = 14;
    for (const char* n : {"scissors", "copy", "paste", "bin", "minus", "cross", "plus", "twin", "pencil", "back", "eye", "move", "split", "folder", "save", "note", "keys", "loop", "grid", "sliders", "find", "target", "lock", "window", "tab.files", "tab.instruments"})
      ui::drawGlyph(s->getCanvas(), ui::glyphNamed(n), {x / z + 8, 12}, 0xffe8eaed, 16), x += 42;
    s->getCanvas()->restore();
    row += int(24 * z) + 12;
  }
  png(s.get(), out + "/glyphs.png");
}

// a dial's hand: free while it turns, on one of the sharp places at rest, equally sharp and heavy at all of them
void hands() {
  int places = 0;
  float last = -1e9f, gap = 0;
  for (float d = 135; d <= 405; d += 0.01f)
    if (const float p = ui::handPlace(d); std::fabs(p - last) > 0.01f) { if (places++) gap = std::max(gap, p - last); last = p; }
  check(places == 61 && gap < 5.6f, "a dial has 60 steps, none over 5.6 degrees (" + std::to_string(places - 1) + ", " + std::to_string(gap) + ")");
  for (float k : {1.f, 1.5f, 1.85f, 2.f, 2.7f}) {
    float soft = 0, off = 0, lo = 9, hi = 0;
    for (float d : {0.f, 5.194f, 10.f, 14.036f, 19.5f, 23.199f, 26.5f, 30.5f, 36.027f, 39.806f, 45.f}) {
      const ui::HandLook l = ui::handLook(d, 4 * k, 8.5f * k, (int)std::max(2.f, std::round(1.8f * k)), 0.91f, 0.16f);
      soft = std::max(soft, l.soft); off = std::max(off, l.uneven); lo = std::min(lo, l.light); hi = std::max(hi, l.light);
    }
    check(soft < 0.36f && off < 0.4f && lo > 0.9f && hi < 1.1f, "sharp and equally heavy at every place at " + std::to_string(k) + " (" + std::to_string(soft) + ", " + std::to_string(off) + ", " + std::to_string(lo) + " to " + std::to_string(hi) + ")");
  }
  ui::HandRest h;
  h.put(200);
  check(h.still() && h.at() == ui::handPlace(200), "set from elsewhere it stands on its place at once");
  check(h.move(222, 1) && !h.changed, "turned it goes free");
  double t = 1;
  while (t < 1.1) h.step(t += 1 / 60.0, 0.15);
  check(std::fabs(h.at() - 222) < 0.01f && !h.still(), "it stands exactly where it is turned");
  int frames = 0;
  while (h.step(t += 1 / 60.0, 0.15) && frames < 100) ++frames;
  check(h.still() && h.at() == ui::handPlace(222) && frames < 24, "then it settles and asks for no more frames (" + std::to_string(frames) + ")");
  check(!h.move(222.2f, t), "a change too small to see leaves it alone");
}

// the Scaling Lab: every pick counts at once, the questions follow from the picks and come to an end
void lab(const std::string& out, const std::string& song) {
  const float z = 1.85f;
  TestHost host;
  host.dir = out + "/lab";
  fs::remove_all(host.dir);
  fs::create_directories(host.dir);
  AppCore app(host, 0, false);
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(2600, 1500, SkColorSpace::MakeSRGB()));
  double now = 0;
  auto run = [&](double s) { for (double t = 0; t < s; t += 1 / 60.0) { now += 1 / 60.0; if (app.needsFrame(now)) { app.draw(surf->getCanvas(), 2600, 1500, 1, now); app.frameDone({1, -1, 16}); } } };
  run(0.3);
  frame::Prefs& P = app.frame().prefs;
  P.set("look.zoom", frame::Json((double)z));
  app.openSong(song);
  run(1);
  app.frame().cmds.run("view.scaleLab");
  run(0.4);
  std::function<ui::View*(ui::View*, const std::string&)> find = [&](ui::View* v, const std::string& n) -> ui::View* {
    if (v->hidden()) return nullptr;
    if (v->describe() == n && !v->asLabel()) return v;
    for (auto& k : v->children()) if (ui::View* f = find(k.get(), n)) return f;
    return nullptr;
  };
  auto at = [&](const std::string& n) -> ui::View* { for (ui::View* l : app.ui().layers()) if (l->winId == "scalelab") return find(l, n); return nullptr; };
  auto press = [&](const std::string& n) {
    ui::View* v = at(n);
    if (!v) { check(false, "the Scaling Lab has " + n); return; }
    const SkRect r = v->winRect();
    const float px = r.centerX() * z, py = r.centerY() * z;
    app.pointer({PointerEvent::Move, px, py, 0, 0, 0});
    app.pointer({PointerEvent::Down, px, py, 0, 1, 0});
    app.pointer({PointerEvent::Up, px, py, 0, 1, 0});
    run(0.6);
  };
  auto shot = [&](const char* n) { app.draw(surf->getCanvas(), 2600, 1500, 1, now, true); png(surf.get(), out + n); };
  check(at("Ruler") != nullptr, "a screen that was not measured starts with the ruler");
  shot("/lab-ruler.png");
  press("Longer");
  const std::string screen = "scalelab.mm.screen";
  check(P.number(screen) > 4.3 && P.number(screen) < 4.4, "Longer makes five centimetres one pixel longer (" + std::to_string(P.number(screen)) + ")");
  press("It matches");
  check(P.flag("scalelab.fits.screen"), "It matches is kept");
  press("Bigger");
  check(std::fabs(P.number("look.zoom") - 1.875) < 1e-6, "Bigger goes to the next size on whole pixels (" + std::to_string(P.number("look.zoom")) + ")");
  P.set("look.zoom", frame::Json((double)z));
  run(0.2);
  press("Picks");
  int n = 0;
  auto go = [&](std::initializer_list<const char*> picks) { for (const char* o : picks) { shot(("/lab-" + std::to_string(++n) + ".png").c_str()); press(o); } };
  P.set("scalelab.votes", [] { frame::Json all = frame::Json::object(), l = frame::Json::array(), v = frame::Json::object(); v.set("c", frame::Json("DL1")); l.push(v); all.set("DL", l); return all; }());  // the old dial question counts for nothing
  check(at("Harder") && !at("Enlarged"), "it begins with what was not picked before");
  go({"Softer"});
  check(at("Mix") != nullptr && at("In between") && at("Whole pixels"), "how the song moves: three answers, the mix among them");
  shot("/lab-move.png");
  go({"Mix"});
  check(ui::sharp.scroll && ui::sharp.detail, "the mix: whole pixels, and waves at their exact height");
  shot("/lab-song-mix.png");
  check(at("Fainter") != nullptr, "then the question that follows from an earlier pick");
  go({"Less faint"});
  check(at("Go through it again") != nullptr && P.number("scalelab.done") == 1, "three new questions, then it ends");
  check(ui::sharp.icons && ui::sharp.iconLine == -1 && ui::sharp.hand < 1.5f && P.number("look.gridBright") == 24, "earlier picks and new ones are both in use");
  press("Go through it again");
  go({"Enlarged", "Bold", "Two pixels", "Clear", "Soft", "Harder", "In between"});
  check(at("Clearer") != nullptr, "a pick brings the question that follows from it");
  go({"Clearer"});
  check(at("Go through it again") != nullptr && P.number("scalelab.done") == 2, "every question answered: it ends");
  shot("/lab-done.png");
  check(!ui::sharp.icons && ui::sharp.iconLine == 1 && ui::sharp.line == 2 && !ui::sharp.wave && ui::sharp.hand == 3 && !ui::sharp.scroll && !ui::sharp.detail && P.number("look.gridBright") == 85, "the picks count for the whole app");
  press("Go through it again");
  check(at("Fitted") != nullptr, "it begins again when asked to");
  if (auto* f = static_cast<ui::TextField*>(at("Say something about this"))) {
    f->setValue("too thin");
    if (f->onChange) f->onChange("too thin");
    check(P.get("scalelab.notes").get("IC") == "too thin", "words are kept with their question");
  } else check(false, "there is a place for words");
  press("Not sure");
  check(frame::scaleVotes(P, "IC").votes == 3 && frame::scaleVotes(P, "IC").best == "IC3" && at("Medium"), "Not sure keeps the pick and goes on");
  press("Back");
  check(at("Fitted") != nullptr, "Back goes to the question before");
  press("Fitted");
  check(ui::sharp.icons, "picked again: the last pick counts");
  if (ui::View* c = at("Thin")) {
    const SkRect r = c->winRect();
    app.pointer({PointerEvent::Move, r.centerX() * z, r.centerY() * z, 0, 0, 0});
    run(0.1);
    check(ui::sharp.iconLine == -1, "pointing at an answer shows it in the whole app");
  } else check(false, "the next question comes by itself");
  for (ui::View* l : app.ui().layers()) if (l->winId == "scalelab") app.ui().closeLayer(l);
  run(0.2);
  check(ui::sharp.iconLine == 1, "closed: back to what was picked");
  ui::sharp = {};
}

int main(int argc, char** argv) {
  std::string out = "pixel-out", song = std::string(FN_REPO_DIR) + "/tools/test-songs/Fractals_remake.audiolab";
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
    if (!std::strcmp(argv[i], "--song")) song = argv[i + 1];
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  fs::create_directories(out);
  glyphs(out);
  for (float z : {1.f, 1.5f, 1.85f, 2.f}) {
    TestHost host;
    host.dir = out + "/state";
    fs::remove_all(host.dir);
    fs::create_directories(host.dir);
    AppCore app(host, 0, false);
    const int W = int(1240 * z), H = int(760 * z);
    auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H, SkColorSpace::MakeSRGB()));
    double now = 0;
    auto run = [&](double s) { for (double t = 0; t < s; t += 1 / 60.0) { now += 1 / 60.0; if (app.needsFrame(now)) { app.draw(surf->getCanvas(), W, H, z, now); app.frameDone({1, -1, 16}); } } };
    run(0.3);
    app.openSong(song);
    run(1);
    ui::ArrangeScreen* A = app.arrangement();
    const float k = A->timeline()->pixelScale();
    const SkRect t = A->timeline()->winRect();
    const SkIRect a = SkIRect::MakeLTRB(int(t.left() * z) + int(30 * z), int(t.top() * z) + int(8 * z), int(t.right() * z) - int(60 * z), int(370 * z));  // over the devices dock
    auto grab = [&] { run(0.6); app.draw(surf->getCanvas(), W, H, z, now, true); SkPixmap pm; surf->peekPixels(&pm); std::vector<uint32_t> v((size_t)W * H); for (int y = 0; y < H; ++y) std::memcpy(&v[(size_t)y * W], pm.addr32(0, y), (size_t)W * 4); return v; };
    A->scrollBy(9.37, 0);
    auto was = grab();
    double x0 = A->view().x0, whole = 0;
    size_t worst = 0, seen = 0;
    for (double d : {0.113, 0.271, 0.052, 0.467}) {
      A->scrollBy(d, 0);
      const double px = (A->view().x0 - x0) * A->view().ppb * k;
      whole = std::max(whole, std::fabs(px - std::round(px)));
      auto is = grab();
      const int n = (int)std::lround(px);
      size_t off = 0;
      seen = 0;
      for (int y = a.top(); y < a.bottom(); ++y)
        for (int x = a.left(); x + n < a.right(); ++x) {
          const uint32_t p = was[(size_t)y * W + (size_t)(x + n)], q = is[(size_t)y * W + (size_t)x];
          int m = 0;
          for (int s = 0; s < 24; s += 8) m = std::max(m, std::abs(int(p >> s & 255) - int(q >> s & 255)));
          off += m > 12;
          ++seen;
        }
      worst = std::max(worst, off);
      was = is;
      x0 = A->view().x0;
    }
    char b[200];
    std::snprintf(b, sizeof b, "%.0f %%: the song scrolls by whole pixels (%.4f off) and keeps them (%.2f %% of the pixels changed)", z * 100, whole, 100.0 * worst / std::max<size_t>(1, seen));
    check(whole < 0.01 && worst < seen / 100, b);
    // a slow hand: many scrolls of a third of a pixel add up
    const double from = A->view().x0;
    for (int i = 0; i < 300; ++i) A->scrollBy(1 / (3 * A->view().ppb * k), 0);
    const double went = (A->view().x0 - from) * A->view().ppb * k;
    std::snprintf(b, sizeof b, "%.0f %%: 300 scrolls of a third of a pixel move it by %.1f pixels", z * 100, went);
    check(std::fabs(went - 100) <= 1, b);
    // zoom in and out again around one point: it stays there
    const float at = t.width() * 0.6f;
    const double beat = A->view().x0 + at / A->view().ppb;
    for (int i = 0; i < 60; ++i) A->zoomAt(1.03, at);
    for (int i = 0; i < 60; ++i) A->zoomAt(1 / 1.03, at);
    const double slid = std::fabs((beat - A->view().x0) * A->view().ppb - at) * k;
    std::snprintf(b, sizeof b, "%.0f %%: after 120 zoom steps the point under the pointer is %.2f pixels away", z * 100, slid);
    check(slid <= 1, b);
    char n[60];
    std::snprintf(n, sizeof n, "/song-%d.png", int(z * 100));
    png(surf.get(), out + n);
  }
  hands();
  lab(out, song);
  std::printf("%d failed\n", gBad);
  return gBad != 0;
}
