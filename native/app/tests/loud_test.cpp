// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the master's loudness button and window and the see-through analyser in the whole app, headless.
//   fortuan_native_loud_test --out DIR [--song FILE] [--engine SECONDS]
// With the test clock (made-up meters): the button, its narrow forms, the window, pin, target, Reset, idle. With --engine
// (FN_ENGINE builds) the song plays in 421Thalamus and the integrated loudness must arrive and start again on Reset.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <thread>

#include "../../engine/core/spec_taps.h"
#include "../../engine/mix/meters.h"
#include "../../engine/mix/channel_loudness.h"
#include "../../dsp/al_loudness.h"
#include "core/ui/win_tab.h"
#include "devices/catalog.h"
#include "devices/dock.h"
#include "devices/song_link.h"
#include "arrange/analyser.h"
#include "arrange/bar_parts.h"
#include "arrange/loudness.h"
#include "core/app_core.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"

namespace fs = std::filesystem;
using namespace fn;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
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
struct Rig {
  TestHost host;
  std::unique_ptr<AppCore> app;
  sk_sp<SkSurface> surf;
  int W = 0, H = 0;
  double now = 0;
  bool real = false;
  void size(int w, int h) { W = w; H = h; surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(w, h, SkColorSpace::MakeSRGB())); }
  int frames(int n) {
    int drawn = 0;
    for (int i = 0; i < n; ++i) {
      now += 1 / 60.0;
      if (real) std::this_thread::sleep_for(std::chrono::milliseconds(16));
      if (!app->needsFrame(now)) continue;
      app->draw(surf->getCanvas(), W, H, 1, now);
      app->frameDone({2.0, -1, 16.7});
      ++drawn;
    }
    return drawn;
  }
  void png(const std::string& p) {
    SkFILEWStream f(p.c_str());
    SkPixmap m;
    if (surf->peekPixels(&m)) SkPngEncoder::Encode(&f, m, {});
  }
  void press(SkPoint p, int button = 0) {
    PointerEvent e;
    e.x = p.x(); e.y = p.y(); e.button = button; e.clicks = 1;
    e.kind = PointerEvent::Move; app->pointer(e);
    e.kind = PointerEvent::Down; app->pointer(e);
    e.kind = PointerEvent::Up; app->pointer(e);
    frames(3);
  }
  void move(SkPoint p) { PointerEvent e; e.kind = PointerEvent::Move; e.x = p.x(); e.y = p.y(); app->pointer(e); }
  void drag(SkPoint a, SkPoint b) {
    PointerEvent e;
    e.x = a.x(); e.y = a.y(); e.clicks = 1;
    e.kind = PointerEvent::Down; app->pointer(e);
    e.kind = PointerEvent::Move;
    for (int i = 1; i <= 8; ++i) { e.x = a.x() + (b.x() - a.x()) * i / 8; e.y = a.y() + (b.y() - a.y()) * i / 8; app->pointer(e); frames(1); }
    e.kind = PointerEvent::Up; app->pointer(e);
    frames(3);
  }
};
SkPoint mid(const ui::View* v) { SkRect r = v->winRect(); return {r.centerX(), r.centerY()}; }
ui::View* find(ui::View* v, const std::string& what) {
  if (v->describe() == what) return v;
  for (auto& k : v->children()) if (ui::View* f = find(k.get(), what)) return f;
  return nullptr;
}
// the engine's own measurement against the published test signals (EBU Tech 3341 and 3342): stereo 1 kHz sines
struct Part { double db, secs; };
void measured(const std::vector<Part>& parts, double I, double range, const char* what) {
  al::dsp::LoudnessMeter l(48000);
  long n = 0;
  for (auto& p : parts) {
    const double a = std::pow(10, p.db / 20);
    for (long k = 0; k < (long)(p.secs * 48000); ++k, ++n) { const float s = (float)(a * std::sin(2 * 3.14159265358979 * 1000 * (double)n / 48000)); l.push(s, s); }
  }
  const double gotI = l.integrated(), gotR = l.range();
  char t[160];
  std::snprintf(t, sizeof t, "%s: %.2f LUFS, range %.1f LU", what, gotI, gotR);
  check((I > 0 || std::fabs(gotI - I) <= 0.1) && (range < 0 || std::fabs(gotR - range) <= 1), t);
}
// a channel's LUFS and true peak are the master's own measurement, and nothing is measured while nobody asks
void channels() {
  al::ChannelLoudness c;
  al::dsp::LoudnessMeter l(44100);
  al::dsp::TruePeak p, q;
  std::vector<float> a(128), b(128);
  auto fill = [&](long n) {
    for (int i = 0; i < 128; ++i) {
      const double t = (double)(n + i) / 44100, swell = 0.3 + 0.25 * std::sin(2 * 3.14159265 * 0.7 * t);
      a[(size_t)i] = (float)(swell * std::sin(2 * 3.14159265 * 11025 * t + 0.785));
      b[(size_t)i] = (float)(swell * 0.5 * std::sin(2 * 3.14159265 * 220 * t));
    }
  };
  float tl = 0, tr = 0;
  al::gLoudWant = 0;
  fill(0);
  c.add(a.data(), b.data(), 128, 44100);
  c.takePeak(tl, tr);
  check(!c.on() && tl == 0 && c.momentary() < -100, "a channel's loudness: nothing is measured while nobody asks");
  al::gLoudWant = al::LOUD_LUFS | al::LOUD_TRUEPEAK;
  double pl = 0, pr = 0, plain = 0;
  for (long n = 0; n < 44100 * 5; n += 128) {
    fill(n);
    c.add(a.data(), b.data(), 128, 44100);
    for (size_t i = 0; i < 128; ++i) { l.push(a[i], b[i]); pl = std::max(pl, p.push(a[i])); pr = std::max(pr, q.push(b[i])); plain = std::max(plain, (double)std::fabs(a[i])); }
  }
  c.takePeak(tl, tr);
  char t[200];
  std::snprintf(t, sizeof t, "a channel's loudness is the master's measurement: %.3f and %.3f LUFS, against %.3f and %.3f", c.momentary(), c.shortTerm(), l.momentary(), l.shortTerm());
  check(std::fabs(c.momentary() - l.momentary()) < 0.001 && std::fabs(c.shortTerm() - l.shortTerm()) < 0.001, t);
  std::snprintf(t, sizeof t, "and its true peak too: %.4f and %.4f, against %.4f and %.4f, the plain peak is %.4f", tl, tr, pl, pr, plain);
  check(std::fabs(tl - pl) < 1e-5 && std::fabs(tr - pr) < 1e-5 && tl > plain * 1.2, t);
  c.silence(0.6, 44100);
  const double fast = c.momentary(), slow = c.shortTerm();
  c.silence(3.2, 44100);
  check(fast < -100 && slow > -40 && c.shortTerm() < -100, "a channel that sleeps falls silent, the fast one first");
  al::gLoudWant = 0;
}
// the analyser's sound data: a 1 kHz sine lies at 1 kHz with a sensible level, equal channels correlate fully
void tapped() {
  namespace sp = al::sptap;
  const size_t N = 65536;
  std::vector<float> l(N), r(N);
  for (size_t i = 0; i < N; ++i) l[i] = r[i] = 0.5f * (float)std::sin(2 * 3.14159265358979 * 1000 * (double)i / 48000);
  auto raw = [](const uint8_t* b, size_t n) { std::string o; char t[4]; for (size_t i = 0; i < n; ++i) { std::snprintf(t, sizeof t, "%02x", b[i]); o += t; } return o; };
  auto quote = [](const std::string& s) { return "\"" + s + "\""; };
  check(sp::reader().line(48000, raw, quote).empty(), "nothing asked for: nothing reported");
  check(sp::ask("@master") == 1, "the master is asked for");
  std::string got;
  for (int k = 0; k < 12; ++k) {
    sp::master(l.data(), r.data(), N - 1, (uint64_t)k * 1600, (uint64_t)(k + 1) * 1600);
    std::this_thread::sleep_for(std::chrono::milliseconds(35));
    const std::string s = sp::reader().line(48000, raw, quote);
    if (!s.empty()) got = s;
  }
  const size_t at = got.find("[\"@master\",\"");
  check(at != std::string::npos, "a report of the master");
  if (at == std::string::npos) return;
  float best = -300;
  int bi = 0;
  for (int i = 0; i < sp::P; ++i) {
    const char* h = got.c_str() + at + 12 + 4 * i;
    auto byte = [](const char* q) { return (int)std::strtol(std::string(q, 2).c_str(), nullptr, 16); };
    const float v = (float)(int16_t)(byte(h) | byte(h + 2) << 8) / 256;
    if (v > best) { best = v; bi = i; }
  }
  const double hz = 20 * std::pow(1000, bi / double(sp::P - 1));
  char t[120];
  std::snprintf(t, sizeof t, "a 1 kHz sine at -6 dB: highest at %.0f Hz with %.1f dB", hz, best);
  check(std::fabs(hz - 1000) < 40 && best > -27 && best < -19, t);  // the web AnalyserNode: -19.6 dB in the middle bin, a little less as a mean of the band
  check(got.find(",1.000,") != std::string::npos, "equal channels: correlation 1");
  sp::ask("");
  check(sp::reader().line(48000, raw, quote).empty(), "asked for nothing again: quiet");
}
// the see-through analyser: opened by its button, every picture, menus, pin, docks, silence
ui::View* begins(ui::View* v, const std::string& what) {
  if (v->describe().rfind(what, 0) == 0) return v;
  for (auto& k : v->children()) if (ui::View* f = begins(k.get(), what)) return f;
  return nullptr;
}
double drawMs(Rig& r, int n) {  // median of n playing frames
  std::vector<double> ms;
  for (int i = 0; i < n; ++i) {
    const auto t = std::chrono::steady_clock::now();
    r.frames(1);
    ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
  }
  double sum = 0;
  for (double m : ms) sum += m;
  return sum / n;
}
// the Visualizer's window: from the Map's right-click menu, its pictures, size, settings, silence
void visual(Rig& r, ui::ArrangeScreen* A, const std::string& out) {
  ui::Visualizer& V = A->viz;
  auto& P = r.app->frame().prefs;
  auto pick = [&](const std::string& label) {  // an entry of the open menu, with the mouse
    ui::View* m = A->window()->topLayer();
    ui::View* e = m ? find(m, label) : nullptr;
    check(e != nullptr, "the menu has " + label);
    if (e) r.press(mid(e));
    r.frames(10);
  };
  const SkRect body0 = A->timeline()->winRect();
  check(!V.panel() && A->engine().spectrumIds.empty(), "the Visualizer is off, and nothing is measured for it");
  const SkRect map = A->overview()->winRect();
  const SkPoint onMap{map.left() + 12, map.centerY()};
  const double before = drawMs(r, 120);
  r.press(onMap, 1);
  r.png(out + "/viz-map-menu.png");
  pick("Visualizer window");
  check(V.panel() && P.flag("layout.viz"), "a right-click on the Map opens its window");
  if (!V.panel()) return;
  check(A->engine().spectrumIds == "@master", "only the master is measured");
  SkRect w0 = V.panel()->winRect();
  check(A->timeline()->winRect() == body0 && w0.width() == 560 && w0.height() == 300, "560 x 300, and nothing beside it moves");
  r.frames(300);
  check(V.sgN > 100 && V.live && V.colRate > 60 && V.colRate < 120, "its pictures run (" + std::to_string((int)V.colRate) + " columns a second)");
  r.png(out + "/viz-window.png");
  const uint64_t f0 = V.panel()->frames;
  const double with = drawMs(r, 120);
  std::printf("     a frame while playing: %.2f ms, with the Visualizer %.2f ms, its picture drawn %d times in 2 s\n", before, with, int(V.panel()->frames - f0));
  check(V.panel()->frames - f0 <= 70, "drawn at most 30 times a second");
  for (const char* m : {"Spectrogram", "Spectrum", "Waveform", "Levels"}) {
    r.press(mid(find(V.panel(), m)));
    r.frames(60);
    check(V.panel()->layout().size() == 1, std::string(m) + " alone");
    r.png(out + "/viz-" + std::string(m) + ".png");
  }
  float edge = 0;
  bool apart = true;
  for (const char* m : {"All", "Spectrogram", "Spectrum", "Waveform", "Levels"}) {
    const SkRect b = find(V.panel(), m)->winRect();
    apart &= b.left() >= edge - 1 && b.width() > 20;
    edge = b.right();
  }
  check(apart, "the five buttons stand side by side");
  r.press(mid(find(V.panel(), "All")));
  // its own right-click menu: the pictures
  w0 = V.panel()->winRect();
  r.press({w0.left() + 200, w0.top() + 100}, 1);
  r.png(out + "/viz-menu.png");
  pick("Peak hold");
  check(!V.state().hold, "Peak hold off");
  V.set([](ui::VizState& s) { s.map = "magma"; s.range = 60; s.hold = true; });
  r.frames(30);
  r.png(out + "/viz-magma.png");
  w0 = V.panel()->winRect();
  check(find(V.panel(), "Close")->winRect().right() <= w0.right() - 4, "with its cross inside");
  r.drag({w0.left() + 200, w0.top() + 100}, {w0.left() + 300, w0.top() + 160});
  check(std::fabs(V.panel()->winRect().left() - w0.left() - 100) < 2, "the window moves by its background");
  w0 = V.panel()->winRect();
  r.drag({w0.right() - 4, w0.bottom() - 4}, {w0.right() + 96, w0.bottom() + 46});
  check(std::fabs(V.panel()->winRect().width() - 660) < 2 && std::fabs(V.panel()->winRect().height() - 350) < 2, "its corner resizes it");
  check(find(V.panel(), "Close")->winRect().right() <= V.panel()->winRect().right() - 4, "the cross is inside");
  r.press(mid(find(V.panel(), "Close")));
  r.frames(120);
  check(!V.panel() && !P.flag("layout.viz") && A->engine().spectrumIds.empty(), "the cross hides it, and the engine stops reporting");
  P.set("layout.viz", frame::Json(true));
  r.frames(10);
  check(V.panel() && std::fabs(V.panel()->winRect().left() - w0.left()) < 2, "the setting shows it again, where it was");
  V.show(false);
  r.frames(120);
}
// the Spectrum button is on the transport bar (Ilja, 24 Dec 2026); where a narrow window or the setting put it in the bar's
// second row, the row comes up, the button is pressed, the row goes again
void pressSpectrum(Rig& r, ui::ArrangeScreen* A) {  // the button in the Map's corner
  const bool was = A->mapShown();
  if (!was) { A->showMap(true); r.frames(20); }
  r.press(mid(A->mapPanel()->specButton()));
  if (!was) A->showMap(false);
  r.frames(30);
}
void analyser(Rig& r, ui::ArrangeScreen* A, const std::string& out) {
  ui::Analysers& N = A->analysers;
  ui::WebButton* B = A->spectrumButton();
  check(B && B->parent() && A->shelf() && (B->parent()->parent() == A->transportRow()->children()[0].get() || B->parent()->parent() == A->shelf()->tray()), "the Spectrum button is on the transport bar, or in its second row in a narrow window");
  A->selTrack = 1;
  const std::string track = A->song()->tracks[1].id;
  const double before = drawMs(r, 120);
  pressSpectrum(r, A);
  ui::AnalyserView* v = N.view("main");
  check(v && N.list().size() == 1 && N.list()[0]->src == std::vector<std::string>({"@master", track}), "it opens the master and the selected track");
  if (!v) return;
  ui::AnaState& s = *N.list()[0];
  r.frames(60);
  check(v->winRect().width() == 460 && v->winRect().height() == 210, "at the web app's size");
  check(!v->moduleRect("spec").isEmpty() && s.count() == 1, "with the spectrum alone");
  check(N.source("@master").sgN > 20 && N.source(track).last.db.size() == 320, "both get the engine's reports");
  r.png(out + "/ana-float.png");
  const uint64_t f0 = v->frames;
  const double with = drawMs(r, 120);
  std::printf("     a frame while playing: %.2f ms, with the analyser open %.2f ms, its picture drawn %d times in 2 s\n", before, with, int(v->frames - f0));
  check(v->frames - f0 <= 70, "its picture is drawn at most 30 times a second");
  // the title row
  auto over = [&] { const SkRect w = v->winRect(); r.move({w.centerX(), w.centerY()}); r.frames(20); };
  auto away = [&] { r.move({4, 990}); r.frames(60); };
  over();
  r.press(mid(begins(v, "Spectrogram:")));
  v = N.view("main");
  check(s.on("sgram") && !v->moduleRect("sgram").isEmpty(), "a module button shows its picture");
  r.press(mid(begins(v, "Spectrogram:")));
  r.press(mid(begins(v, "Spectrum:")));
  check(s.on("spec") && s.count() == 1, "one module always stays on");
  const SkPoint a = mid(begins(v, "Phase:")), b = mid(begins(v, "Spectrum:"));
  r.drag(a, b);
  check(s.mods[0].first == "corr" && !s.on("corr"), "a module button dragged onto another takes its place");
  // the menu with the three dots
  auto more = [&](const std::string& label) -> bool {
    over();
    ui::View* b = begins(v, "More:");
    if (b) r.press(mid(b));
    ui::View* m = A->window()->topLayer();
    ui::View* e = m && m != v ? find(m, label) : nullptr;
    if (e) r.press(mid(e)); else r.press({20, 300});
    r.frames(5);
    v = N.view("main");
    return e != nullptr;
  };
  check(more("Peak line on spectrum") && !s.hold, "More: Peak line off");
  check(more("Peak line on spectrum") && s.hold, "and on");
  {
    std::set<std::string> has, sub;
    bool sources = false;
    for (auto& m : v->moreMenu()) { has.insert(m.label); if (m.label == "Compare with") for (auto& k : m.kids) sources |= k.label == A->song()->tracks[0].name; }
    std::string gone;
    for (const char* l : {"Peak line on spectrum", "Compare with", "Colours and spectrum height", "Where analyser sits", "Opens again next time", "Back to its first place", "Close analyser"}) if (!has.count(l)) gone += std::string(" ") + l + ";";
    check(gone.empty() && sources, "More holds what the row does not:" + (gone.empty() ? std::string(" all there") : gone));
  }
  over();
  r.press(mid(begins(v, "More:")));
  r.move({4, 990});
  r.frames(120);
  check(v->shown01() >= 1, "its row stays while its menu is open");
  r.png(out + "/ana-more.png");
  r.press({20, 300});
  // at rest: the picture alone. The row comes and goes, the picture stands
  away();
  SkRect w0 = v->winRect();
  check(v->shown01() == 0 && v->row()->hidden(), "the pointer away: no row");
  check(ui::winTabOf(v) == nullptr, "it has no title of its own");
  r.png(out + "/ana-rest.png");
  auto inside = [&](SkPoint p) { const ui::View* q = A->window()->viewAt(p); while (q && q != v) q = q->parent(); return q != nullptr; };
  const SkPoint up{w0.left() + 40, w0.top() - 20};
  check(!inside(up), "a press where the row would be goes to what is behind");
  const SkRect m0 = v->moduleRect("spec");
  r.move({w0.centerX(), w0.top() - 14});
  r.frames(1);
  const uint64_t lay = A->window()->stats().layouts;
  r.frames(20);
  check(v->shown01() >= 1 && !v->row()->hidden() && inside(up), "within 16 points of it the row comes out above it");
  check(A->window()->stats().layouts - lay <= 1, "nothing is laid out while it slides");
  const SkRect R = v->row()->winRect();
  check(v->winRect() == w0 && v->moduleRect("spec") == m0, "the picture has not moved by a point");
  check(R.bottom() < w0.top() && (std::fabs(R.left() - w0.left()) < 1 || std::fabs(R.right() - 1916) < 1) && R.right() <= 1917, "the row stands above the picture, from its left as far as the window goes");
  r.png(out + "/ana-near.png");
  r.move({4, 990});
  r.frames(20);
  check(v->shown01() >= 1, "a third of a second after the pointer left it is still there");
  r.frames(20);
  check(v->shown01() == 0, "0.4 seconds after, it goes");
  {  // a drag that only passes over it
    PointerEvent e; e.clicks = 1; e.kind = PointerEvent::Down; e.x = 900; e.y = 400; const SkRect t = A->timeline()->winRect(); e.x = t.centerX(); e.y = t.bottom() - 30;
    r.app->pointer(e); e.kind = PointerEvent::Move; e.x = w0.centerX(); e.y = w0.centerY(); r.app->pointer(e); r.frames(20);
    const bool out2 = v->shown01() > 0;
    e.kind = PointerEvent::Up; e.x = t.centerX(); e.y = t.bottom() - 30; r.app->pointer(e); r.frames(5);
    check(!out2, "a drag that passes over it does not bring the row");
  }
  ui::Tween::instant = true;
  r.move({w0.centerX(), w0.centerY()}); r.frames(1);
  check(v->shown01() >= 1, "Fewer animations: it is there at once");
  r.move({4, 990}); r.frames(60);
  ui::Tween::instant = false;
  // moved by any place, and at the top of the window the row goes under it
  r.drag({w0.centerX(), w0.centerY()}, {w0.centerX(), 40 + w0.height() / 2 - 30});
  over();
  check(v->winRect().top() < 30 && v->row()->winRect().top() > v->winRect().bottom(), "no room above it: the row stands under the picture");
  r.png(out + "/ana-under.png");
  r.drag(mid(v), {w0.centerX(), w0.centerY()});
  // a source goes by its chip and comes by the menu
  over();
  r.press(mid(find(v->row(), "Master")));
  r.frames(5);
  check(s.src == std::vector<std::string>({track}) && N.view("main") == v && v->shown01() >= 1, "a click on a source takes it out, the row stays");
  r.press(mid(find(v->row(), A->song()->tracks[1].name)));
  check(s.src.size() == 1, "the last source stays");
  v->take("@master", true);
  s.src = {"@master", track};
  r.frames(5);
  away();
  w0 = v->winRect();
  r.drag({w0.left() + 200, w0.top() + 100}, {w0.left() - 100, w0.top() + 200});
  check(std::fabs(v->winRect().left() - w0.left() + 300) < 2 && std::fabs(v->winRect().top() - w0.top() - 100) < 2, "it moves by any place of it");
  w0 = v->winRect();
  r.drag({w0.right() - 5, w0.bottom() - 5}, {w0.right() + 295, w0.bottom() + 95});
  check(std::fabs(v->winRect().width() - 760) < 2 && std::fabs(v->winRect().height() - 310) < 2, "its corner resizes it");
  for (auto& m : s.mods) if (!m.second) v->toggleModule(m.first);
  r.frames(240);
  r.png(out + "/ana-all.png");
  for (const char* col : {"heat", "tri", "bass", "fire", "ice", "spectral", "white", "rainbow", "logo"}) { s.col = col; v->invalidate(); r.frames(3); }
  s.col = "heat";
  v->invalidate();
  r.frames(30);
  r.png(out + "/ana-heat.png");
  std::printf("     a frame with every picture floating: %.2f ms\n", drawMs(r, 120));
  // right-click menu
  const SkPoint in{v->winRect().left() + 60, v->winRect().top() + 100};
  r.press(in, 1);
  check(v->window()->topLayer() != v, "a right-click opens its menu");
  r.png(out + "/ana-menu.png");
  r.press({20, 300});
  // docks
  const float body0 = A->timeline()->winRect().height(), wide0 = A->timeline()->winRect().width();
  for (const char* d : {"bottom", "top", "left", "right"}) {
    N.setDock(s, d);
    r.frames(60);
    v = N.view("main");
    check(v && !v->winRect().isEmpty(), std::string("docked: ") + d);
    r.png(out + "/ana-" + d + ".png");
    const SkRect t = A->timeline()->winRect();
    if (std::string(d) == "bottom") std::printf("     a frame with every picture docked: %.2f ms\n", drawMs(r, 120));
    if (std::string(d) == "bottom" || std::string(d) == "top") check(std::fabs(t.height() - body0 + 160) < 2, "  the arrangement makes room (" + std::to_string((int)t.height()) + ")");
    else check(std::fabs(t.width() - wide0 + 250) < 2, "  the arrangement makes room (" + std::to_string((int)t.width()) + ")");
  }
  w0 = v->winRect();
  r.drag({w0.left() + 2, w0.centerY()}, {w0.left() - 98, w0.centerY()});
  check(std::fabs(v->winRect().width() - 350) < 2, "a docked one is resized at its edge");
  check(r.app->frame().prefs.text("analyser.open").find("\"right\"") != std::string::npos, "a docked analyser is kept for the next start");
  N.setDock(s, "float");
  r.frames(5);
  v = N.view("main");
  check(more("Opens again next time") && s.pin, "More: Opens again next time");
  away();
  r.press({600, 300});
  check(N.view("main") == v, "a click elsewhere leaves it open");
  // silence: nothing is drawn after two seconds
  A->stop();
  r.frames(240);
  const uint64_t f1 = v->frames;
  const int idle = r.frames(120);
  check(v->frames == f1 && idle <= 10, "stopped: its picture rests (" + std::to_string(idle) + " frames in two seconds)");
  A->play(0);
  r.frames(60);
  check(v->frames > f1 + 10, "it moves again with the sound");
}
// the ways to it (Ilja's picks b, c, d, e, 27 Dec 2026): the small picture in the bar, a click on a level, its key, a Pro EQ
void ways(Rig& r, ui::ArrangeScreen* A, const std::string& out) {
  ui::Analysers& N = A->analysers;
  auto& P = r.app->frame().prefs;
  auto src = [&] { return N.list().empty() ? std::vector<std::string>{} : N.list()[0]->src; };
  auto id = [&](int t) { return A->song()->tracks[(size_t)t].id; };
  if (N.isOpen()) N.closeAll();
  A->stop();
  r.frames(240);
  // ---- the small picture
  const double without = [&] { A->play(0); r.frames(60); return drawMs(r, 240); }();
  A->stop(); r.frames(240);
  A->hideControl("transport.spectrumMini", false);
  r.frames(20);
  ui::AnaMini* M = A->spectrumMini();
  check(M && M->seen() && M->winRect().width() > 40, "the small spectrum is on the transport bar");
  uint64_t f0 = M->frames;
  int idle = r.frames(120);
  check(M->frames == f0 && idle <= 6, "stopped: it is not drawn, and asks for no frame (" + std::to_string(idle) + ")");
  A->play(0);
  r.frames(60);
  f0 = M->frames;
  const double with = drawMs(r, 240);
  const int drawn = int(M->frames - f0);
  std::printf("     a frame while playing: %.3f ms, with the small spectrum %.3f ms, drawn %d times in 4 s\n", without, with, drawn);
  check(A->engine().spectrumIds == "@master", "the master is measured for it, once");
  check(drawn > 60 && drawn <= 140, "drawn when a report came, about 30 times a second");
  r.png(out + "/mini.png");
  r.press(mid(M));
  check(N.isOpen(), "a click on it opens the analyser");
  if (ui::AnalyserView* v = N.view("main")) check(v->alpha < 1, "which grows out of it");
  r.frames(20);
  if (ui::AnalyserView* v = N.view("main")) check(v->alpha == 1 && v->shown01() == 1, "and stands there with its row out");
  r.move({4, 990});
  r.frames(110);
  if (ui::AnalyserView* v = N.view("main")) check(v->shown01() == 0, "which goes after two seconds");
  r.press(mid(M));
  r.frames(30);
  check(!N.isOpen() && !N.view("main"), "another click closes it");
  ui::Tween::instant = true;
  r.press(mid(M));
  if (ui::AnalyserView* v = N.view("main")) check(v->alpha == 1, "Fewer animations: it does not grow, it is there");
  r.press(mid(M));
  ui::Tween::instant = false;
  check(!N.isOpen(), "and gone");
  // hidden: nothing is measured for it
  A->hideControl("transport.spectrumMini", true);
  r.frames(150);
  check(A->engine().spectrumIds.empty(), "hidden in Customise buttons: the engine stops reporting");
  A->hideControl("transport.spectrumMini", false);
  // ---- a click on a level
  auto level = [&](int t) { const SkRect h = A->headers()->winRect(), m = A->headers()->meterRect(t); return SkPoint{h.left() + m.centerX(), h.top() + m.centerY()}; };
  A->stop();
  r.frames(200);
  A->headers()->clearOver(-1);
  r.press(level(2));
  check(src() == std::vector<std::string>({"@master", id(2)}) && A->selTrack == 2, "a click on a track's level: the Master and that track, which is selected");
  r.press(level(1));
  check(src() == std::vector<std::string>({"@master", id(1)}), "on another one: that track");
  r.press(level(1));
  check(!N.isOpen(), "the same one again closes it");
  const std::string first = id(1);
  r.drag(level(1), {level(1).x() - 30, level(1).y() + 4 + A->rowHeight(1) * 1.2f});
  check(!N.isOpen(), "a drag from a level still moves the track");
  if (id(1) != first) A->undo();
  r.frames(5);
  {
    r.app->showDevices(false);
    A->view().y0 = 1e6;  // the Master's row is under the last track
    A->viewChanged();
    r.frames(30);
    const SkRect h = A->headers()->winRect(), m = A->headers()->masterLevel();
    r.press({h.left() + m.centerX(), h.top() + m.centerY()});
    r.png(out + "/ana-master-level.png");
    check(src() == std::vector<std::string>({"@master"}), "the Master's level: the Master alone");
    r.press({h.left() + m.centerX(), h.top() + m.centerY()});
    check(!N.isOpen(), "and away again");
    A->view().y0 = 0;
    A->viewChanged();
    r.frames(30);
  }
  // ---- its key
  auto key = [&](Key k, uint32_t mods) { r.app->key({true, false, k, mods}); r.app->key({false, false, k, mods}); r.frames(3); };
  A->selTrack = 1;
  key(Key::V, kShift);
  check(N.isOpen(), "Shift+V shows it");
  key(Key::V, kShift);
  check(!N.isOpen(), "Shift+V hides it");
  key(Key::V, kShift);
  key(Key::Escape, 0);
  check(!N.isOpen(), "Escape closes it too");
  // ---- with a Pro EQ
  dev::DevicesDock* D = r.app->devicesDock();
  A->song()->addFx(1, dev::newFx(*dev::Catalog::get().fx("eq"), "anaeq"));
  A->song()->addFx(1, dev::newFx(*dev::Catalog::get().fx("comp"), "anacomp"));
  A->edited(true);
  A->selectTrack(1);
  r.app->showDevices(true);
  r.frames(60);
  check(!N.isOpen(), "a track with a Pro EQ in the devices: nothing opens by itself");
  D->pick({"anaeq"});
  r.frames(5);
  check(N.isOpen() && N.byItself() && src() == std::vector<std::string>({"@master", id(1)}), "its Pro EQ selected: the analyser comes with that track beside the Master");
  if (ui::AnalyserView* v = N.view("main")) check(v->shown01() == 0, "quietly, without its row");
  r.png(out + "/ana-eq.png");
  r.app->key({true, false, Key::Escape, 0});
  check(N.isOpen() && D->picked().empty(), "Escape lets go of the EQ: the one that came by itself does not take the key");
  D->pick({"anaeq"});
  r.frames(5);
  D->pick({"anacomp"});
  r.frames(5);
  check(!N.isOpen(), "another device selected: it leaves");
  D->pick({"anaeq"});
  r.frames(5);
  A->selectTrack(2);
  r.frames(5);
  check(!N.isOpen(), "another track: it leaves");
  A->selectTrack(1);
  r.frames(5);
  D->pick({"anaeq"});
  r.frames(5);
  if (ui::AnalyserView* v = N.view("main")) { const SkPoint c = mid(v); r.drag(c, {c.x() - 60, c.y() + 40}); }
  D->pick({});
  r.frames(5);
  check(N.isOpen() && !N.byItself(), "moved by hand meanwhile: it stays when the EQ is let go");
  N.closeAll();
  r.frames(3);
  key(Key::V, kShift);
  D->pick({"anaeq"});
  r.frames(5);
  D->pick({});
  r.frames(5);
  check(N.isOpen(), "opened by hand before: the EQ changes nothing and does not take it away");
  key(Key::V, kShift);
  {  // worked in, not selected by its name
    dev::DevicePanel *p = nullptr, *q = D->chain()->panels()[0];  // the song's own EQ, which is in sight
    for (dev::DevicePanel* k : D->chain()->panels()) if (!p && k->state().type == "eq") p = k;
    const SkRect w = p->winRect();
    r.press({w.left() + 200, w.centerY() + 50});
    check(N.isOpen() && N.byItself(), "a press in the Pro EQ brings it too");
    r.frames(60);
    check(N.isOpen(), "and it stays while one works there");
    r.press({q->winRect().left() + 160, q->winRect().bottom() - 12});
    r.frames(5);
    check(!N.isOpen(), "a press in another device: it leaves");
  }
  D->pick({"anaeq"});
  r.frames(5);
  r.app->showDevices(false);
  r.frames(40);
  check(!N.isOpen(), "the devices closed: it leaves");
  r.app->showDevices(true);
  r.frames(40);
  D->pick({});
  r.frames(5);
  P.set("analyser.withEq", frame::Json(false));
  D->pick({"anaeq"});
  r.frames(10);
  check(!N.isOpen(), "the setting off: nothing comes");
  P.set("analyser.withEq", frame::Json(true));
  r.frames(5);
  N.closeAll();
  D->pick({});
  r.app->showDevices(false);
  r.frames(40);
  A->hideControl("transport.spectrumMini", true);
}
void orbits(Rig& r, ui::ArrangeScreen* A, const std::string& out) {
  ui::TempoOrbit* o = A->orbit();
  auto& P = r.app->frame().prefs;
  check(o && o->hidden(), "the tempo orbit is off by default");
  A->play(0);
  const double before = drawMs(r, 120);
  P.set("look.tempoOrbit", frame::Json(true));
  r.frames(20);
  const SkRect t = A->timeline()->winRect();
  SkRect b = o->winRect();
  check(!o->hidden() && std::fabs(b.right() - t.right() + 10) < 2 && std::fabs(b.top() - t.top() - 10) < 2, "the switch shows it at the top right");
  uint64_t f = o->frames;
  const double with = drawMs(r, 120);
  std::printf("     a frame while playing: %.2f ms, with the tempo orbit %.2f ms, drawn %d times in 2 s\n", before, with, int(o->frames - f));
  check(o->frames > f + 10 && o->frames - f <= 80, "it moves with the song, without a redraw every frame");
  r.png(out + "/orbit.png");
  r.drag(mid(o), {t.left() + 200, t.bottom() - 100});
  b = o->winRect();
  check(o->corner() == "bl" && std::fabs(b.left() - t.left() - 10) < 2 && std::fabs(b.bottom() - t.bottom() + 10) < 2, "dragged, it lands on the nearest corner");
  r.size(1500, 900);
  r.frames(10);
  check(std::fabs(o->winRect().bottom() - A->timeline()->winRect().bottom() + 10) < 2, "it keeps to its corner in a smaller window");
  r.size(1920, 1000);
  r.frames(10);
  A->stop();
  r.frames(60);
  f = o->frames;
  r.frames(120);
  check(o->frames == f, "stopped: it is not redrawn");
  A->locate(35);
  r.frames(3);
  check(o->frames > f, "a jump of the stopped song is shown");
  r.press(mid(o), 1);
  check(o->window()->topLayer() != nullptr, "a right-click opens its menu");
  r.png(out + "/orbit-menu.png");
  r.press({900, 20});
  o->onHide();
  r.frames(5);
  check(o->hidden() && !P.flag("look.tempoOrbit"), "its menu hides it, the switch follows");
  P.set("look.tempoOrbit", frame::Json(true));
  r.frames(3);
  A->play(0);
  r.frames(10);
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "loud-out", song = std::string(FN_REPO_DIR) + "/tools/test-songs/Fractals_remake.audiolab";
  double engine = 0;
  for (int i = 1; i + 1 < argc; i += 2) {
    std::string a = argv[i];
    if (a == "--out") out = argv[i + 1];
    else if (a == "--song") song = argv[i + 1];
    else if (a == "--engine") engine = std::atof(argv[i + 1]);
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  fs::remove_all(out + "/state");
  fs::create_directories(out + "/state");
#ifdef FN_ENGINE
  if (engine > 0) song::useThalamus(argv[0]);
#endif
  if (engine <= 0) {
    measured({{-23, 20}}, -23, -1, "Tech 3341 case 1");
    measured({{-33, 20}}, -33, -1, "Tech 3341 case 2");
    measured({{-36, 10}, {-23, 60}, {-36, 10}}, -23, -1, "Tech 3341 case 3");
    measured({{-72, 10}, {-36, 10}, {-23, 60}, {-36, 10}, {-72, 10}}, -23, -1, "Tech 3341 case 4");
    measured({{-26, 20}, {-20, 20.1}, {-26, 20}}, -23, -1, "Tech 3341 case 5");
    measured({{-20, 20}, {-30, 20}}, 1, 10, "Tech 3342 case 1");
    measured({{-20, 20}, {-15, 20}}, 1, 5, "Tech 3342 case 2");
    measured({{-40, 20}, {-20, 20}}, 1, 20, "Tech 3342 case 3");
  }
  if (engine <= 0) tapped();
  if (engine <= 0) channels();
  {  // the plus-minus: none at first, wide for a sound that jumps, narrower the longer it is heard, settled for an even one
    auto heard = [](double secs, double jump) {
      ui::LoudModel m;
      ui::LoudWindow w(m, false, nullptr);
      song::Meter t;
      t.lufsI = -14;
      for (int i = 0; i < (int)(secs * 10); ++i) { t.lufsM = t.lufsS = (float)(-14 + (i / 4 % 2 ? jump : -jump)); m.step(i * 0.1, &t, true); }
      return m.plusMinus();
    };
    const float none = heard(1, 3), some = heard(20, 3), more = heard(200, 3), even = heard(20, 0);
    char t[120];
    std::snprintf(t, sizeof t, "Plus-minus: %.2f after 1 s, %.2f after 20, %.2f after 200, %.2f for an even sound", none, some, more, even);
    check(none < 0 && some > 0.3 && more > 0 && more < some / 2.5 && even >= 0 && even < 0.01, t);
  }
  song::setSimMeters(engine <= 0);
  Rig r;
  r.host.dir = out + "/state";
  r.size(1920, 1000);
  r.app = std::make_unique<AppCore>(r.host, 0, false);
  r.frames(10);
  check(r.app->openSong(song), "the song opens");
  r.frames(20);
  ui::ArrangeScreen* A = r.app->arrangement();
  ui::LoudModel& L = A->loud;
  ui::LoudButton* B = A->loudButton();
  if (engine > 0) {
    r.real = true;
    for (int i = 0; i < 3000 && A->engine().loading(); ++i) r.frames(1);
    A->play(128);
    r.frames(int(engine * 60));
    std::printf("421Thalamus: S %.1f I %.1f range %.1f peak %.3f\n", L.S, L.I, L.lra, L.tpMax);
    check(L.S > -60 && L.S < 3, "short-term loudness arrives from 421Thalamus");
    check(std::fabs(L.I - L.S) < 12 && L.I > -60, "integrated loudness arrives from 421Thalamus");
    check(L.tpMax > 0.01f, "the highest true peak arrives");
    check(L.count() > int(engine * 7), "the history gets about ten points a second (" + std::to_string(L.count()) + ")");
    r.press(mid(B));
    check(L.window != nullptr, "a click on the button opens the window");
    r.frames(10);
    r.png(out + "/loud-engine.png");
    A->selTrack = 1;
    r.press({900, 20});
    pressSpectrum(r, A);
    ui::AnaState& s = *A->analysers.list()[0];
    for (auto& m : s.mods) m.second = true;
    s.w = 760; s.h = 300; s.x = 500;
    A->analysers.changed(true);
    const auto t0 = std::chrono::steady_clock::now();
    r.frames(240);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    ui::AnaSource &m = A->analysers.source("@master"), &t = A->analysers.source(A->song()->tracks[1].id);
    std::printf("421Thalamus in %.1f s: master %d columns, track %d columns\n", secs, (int)m.sgN, (int)t.sgN);
    check(std::fabs(m.sgN / secs - 60) < 8 && std::fabs(t.sgN / secs - 60) < 8, "the master's and the track's pictures arrive about 30 times a second");
    float mx = -200;
    for (float v : m.last.db) mx = std::max(mx, v);
    check(mx > -60 && mx < 0, "the master's spectrum has a sensible level (" + std::to_string(mx) + " dB)");
    r.png(out + "/ana-engine.png");
    A->stop();
    r.frames(60);
    L.reset();
    r.frames(60);
    check(L.I < -69 && L.tpMax < 0.01f, "Reset starts the integrated measurement again in the engine");
    r.app.reset();
    std::printf("%d failed\n", gFails);
    return gFails ? 1 : 0;
  }
  A->hideControl("transport.spectrumMini", true);  // it measures the master all the time: checked by itself in ways()
  r.frames(5);
  check(B && B->winRect().width() >= 44 && B->winRect().width() < 60, "the loudness button is in the bar, small");
  check(B->winRect().left() > A->findControl("transport.mixer")->view->winRect().right() + 2, "it is a button of its own, right of the Mixer button");
  A->play(0);
  r.frames(60 * 8);
  check(L.count() > 60, "the history fills while the song plays (" + std::to_string(L.count()) + ")");
  r.png(out + "/loud-bar.png");
  r.press(mid(B));
  check(L.window != nullptr, "a click opens the window");
  r.frames(30);
  r.png(out + "/loud-window.png");
  check(L.window && L.window->message().rfind("On target.", 0) == 0, "Spotify's -14 and -14.6 measured: on target");
  L.setTarget("psy");
  r.frames(5);
  check(L.window->message().find("7.6 dB quieter") != std::string::npos, "a target of -7: " + L.window->message());
  L.setTarget("ebu");
  r.frames(5);
  check(L.window->message().find("8.4 dB louder") != std::string::npos, "a target of -23: " + L.window->message());
  L.setTarget("spot");
  // moved by its title
  SkRect w0 = L.window->winRect();
  r.drag({w0.left() + 60, w0.top() + 18}, {w0.left() + 360, w0.top() - 182});
  SkRect w1 = L.window->winRect();
  check(std::fabs(w1.left() - w0.left() - 300) < 2 && std::fabs(w1.top() - w0.top() + 200) < 2, "the window moves by its title");
  // pinned: small, see-through, stays open
  r.press(mid(find(L.window, "Pin: stays open while you work, as see-through glass")));
  check(L.window && L.window->pinned() && std::fabs(L.window->winRect().left() - w1.left()) < 1, "Pin keeps its place");
  r.frames(20);
  r.png(out + "/loud-pinned.png");
  r.press({1400, 300});
  check(L.window != nullptr, "pinned: a click elsewhere leaves it open");
  r.press(mid(find(L.window, "Unpin")));
  check(L.window && !L.window->pinned(), "Unpin brings the full window back");
  r.press({1500, 60});
  check(L.window == nullptr, "not pinned: a click elsewhere closes it");
  r.press(mid(B));
  r.press(mid(B));
  check(L.window == nullptr, "the button closes it again");
  // the narrow forms: nothing leaves the bar
  for (int w : {1600, 1440, 1360, 1280}) {
    r.size(w, 900);
    r.frames(10);
    const SkRect c = A->cpuMeter()->winRect(), b = B->winRect();
    check(c.right() <= w - 10 && b.width() >= 44, "a window of " + std::to_string(w) + ": the bar ends at " + std::to_string((int)c.right()));
    r.png(out + "/loud-bar-" + std::to_string(w) + ".png");
  }
  r.size(1920, 1000);
  r.frames(10);
  // the loudness window opens the analyser
  r.press(mid(B));
  r.press(mid(find(L.window, "Analyser")));
  check(!L.window && A->analysers.isOpen(), "Analyser closes the loudness window and opens the analyser");
  pressSpectrum(r, A);
  check(!A->analysers.isOpen() && !A->analysers.view("main") && A->engine().spectrumIds.empty(), "the Spectrum button closes it, and the engine stops reporting");
  visual(r, A, out);
  analyser(r, A, out);
  orbits(r, A, out);
  {
    const std::string kept = r.app->frame().prefs.text("analyser.open");
    ways(r, A, out);
    A->analysers.restore(kept);
    A->analysers.changed(true);
    r.frames(5);
  }
  A->viz.show(true);
  r.frames(10);
  // at rest nothing is drawn
  A->stop();
  r.frames(240);
  const int idle = r.frames(120);
  check(idle <= 10, "stopped: " + std::to_string(idle) + " frames drawn in two seconds");
  L.setTarget("club");
  r.app->frame().prefs.save();
  r.app.reset();
  Rig q;
  q.host.dir = out + "/state";
  q.size(1920, 1000);
  q.app = std::make_unique<AppCore>(q.host, 0, false);
  q.frames(5);
  ui::AnalyserView* kept = q.app->arrangement()->analysers.view("main");
  check(kept && q.app->arrangement()->analysers.list()[0]->pin && kept->shown01() == 0, "the analyser with the tick at Opens again next time is there at the next start, at rest");
  check(q.app->arrangement()->viz.panel() && q.app->arrangement()->viz.state().map == "magma", "the Visualizer is back at the next start, with its pictures");
  check(!q.app->arrangement()->orbit()->hidden() && q.app->arrangement()->orbit()->corner() == "bl", "the tempo orbit is back in its corner at the next start");
  check(std::string(q.app->arrangement()->loud.target().id) == "club", "the target is kept for the next start");
  q.app.reset();
  std::printf("%d failed\n", gFails);
  return gFails ? 1 : 0;
}
