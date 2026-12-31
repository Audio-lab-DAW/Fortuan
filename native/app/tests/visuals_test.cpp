// Fortuan Native: the Visuals. The Show on its own (what a note does to the picture, flashes, rest), then the command in the
// whole app with a made-up second screen.
//   fortuan_native_visuals_test --out DIR      (exit 0 = every check passed)
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "frame/frame.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "include/encode/SkPngEncoder.h"
#include "platform/fontmgr.h"
#include "song/song.h"
#include "visuals/wall.h"

namespace fs = std::filesystem;
using namespace fn;
using visuals::Moment;
using visuals::Show;

namespace {
int gFails = 0;
void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok) ++gFails;
}
struct TestHost : Host {
  std::string dir;
  bool second = false, wall = false;
  int wakes = 0;
  sk_sp<SkFontMgr> fm = makeSystemFontMgr();
  void requestFrame() override {}
  void setClipboardText(const std::string&) override {}
  std::string clipboardText() override { return ""; }
  void openFileDialog(std::function<void(std::vector<std::string>)> done) override { done({}); }
  void toggleFullScreen() override {}
  void minimize() override {}
  void quit() override {}
  std::string settingsDir() override { return dir; }
  sk_sp<SkFontMgr> fontMgr() override { return fm; }
  std::string backendName() override { return "CPU raster"; }
  double displayHz() override { return 60; }
  bool wallWindow(bool on) override { wall = on && second; return wall; }
  void wallWake() override { ++wakes; }
  bool wallCan() override { return true; }
  std::string wallScreenName() override { return second ? "Projector" : ""; }
};

// the mean brightness of a part of the picture, 0..255
double light(SkSurface& s, int x0, int y0, int x1, int y1) {
  SkBitmap b;
  b.allocN32Pixels(s.width(), s.height());
  s.readPixels(b, 0, 0);
  double sum = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) { const SkColor c = b.getColor(x, y); sum += (SkColorGetR(c) + SkColorGetG(c) + SkColorGetB(c)) / 3.0; }
  return sum / ((x1 - x0) * (y1 - y0));
}
void png(SkSurface& s, const std::string& path) {
  SkPixmap pm;
  SkFILEWStream f(path.c_str());
  if (s.peekPixels(&pm)) SkPngEncoder::Encode(&f, pm, {});
}
}  // namespace

int main(int argc, char** argv) {
  std::string out = "visuals-out";
  for (int i = 1; i + 1 < argc; ++i)
    if (std::string(argv[i]) == "--out") out = argv[i + 1];
  fs::remove_all(out);
  fs::create_directories(out + "/state");
  auto s = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(640, 360, SkColorSpace::MakeSRGB()));
  SkCanvas* c = s->getCanvas();

  check(visuals::soundOf(36, true) == visuals::Sound::Kick && visuals::soundOf(38, true) == visuals::Sound::Snare &&
            visuals::soundOf(42, true) == visuals::Sound::Hat && visuals::soundOf(36, false) == visuals::Sound::Note,
        "a kit's notes are kick, snare and hats; an instrument's are notes");
  {
    Show v;
    Moment m;
    m.now = 100;
    v.draw(c, 640, 360, m);
    const double top = light(*s, 0, 0, 640, 90), bottom = light(*s, 0, 270, 640, 360);
    check(!v.moving(100, false), "nothing played, song stopped: nothing to draw again");
    v.hit(36, 1, true, 100);
    m.now = 100.02;
    v.draw(c, 640, 360, m);
    check(light(*s, 0, 270, 640, 360) > bottom + 15, "a kick lights the picture from below");
    png(*s, out + "/kick.png");
    v.hit(38, 1, true, 101);
    m.now = 101.01;
    v.draw(c, 640, 360, m);
    check(light(*s, 0, 0, 640, 90) > top + 15, "a snare flashes from above");
    png(*s, out + "/snare.png");
    v.hit(38, 1, true, 101.1);
    check(v.flashedAt() == 101, "a second snare right after does not flash again");
    v.hit(38, 1, true, 101.5);
    check(v.flashedAt() == 101.5, "a later one does");
    check(v.moving(103, false) && !v.moving(101.5 + Show::kRest + .1, false), "it moves for a while after the last note, then rests");
    check(v.moving(500, true), "it moves while the song plays");
    m = {200, 0, true, -1};
    const int a = v.scene(m);
    m.beat = 33;
    check(a == 0 && v.scene(m) == 1, "without parts, a new picture every 8 bars");
    m.part = 3;
    check(v.scene(m) == 3, "with parts, the part says which picture");
  }
  {
    TestHost host;
    host.dir = out + "/state";
    auto app = std::make_unique<AppCore>(host, 0, false);
    double now = 0;
    auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1280, 800, SkColorSpace::MakeSRGB()));
    auto settle = [&](double sec) {
      for (double t = 0; t < sec; t += 1 / 30.0) {
        now += 1 / 30.0;
        if (app->needsFrame(now)) { app->draw(surf->getCanvas(), 1280, 800, 1, now); app->frameDone({2.0, -1, 1000 / 60.0}); }
      }
    };
    settle(.3);
    app->newSong("");
    settle(.5);
    visuals::Wall* w = app->visuals();
    ui::ArrangeScreen* A = app->arrangement();
    check(w && A, "the app has the Visuals");
    if (!w || !A) return 1;
    const std::string track = A->song()->tracks.empty() ? "" : A->song()->tracks[0].id;
    app->frame().cmds.run("view.visuals");
    check(!w->on() && !host.wall, "with one screen the command opens nothing");
    A->played(track, 60, .8f, true, 0);
    check(host.wakes == 0 && !w->needsFrame(now), "closed, a note costs nothing");
    host.second = true;
    app->frame().cmds.run("view.visuals");
    check(w->on() && host.wall, "with a second screen it opens");
    const int before = host.wakes;
    A->played(track, 60, .8f, true, 0);
    check(host.wakes > before && w->needsFrame(100), "a played note wakes it");
    w->draw(c, 640, 360, 100);
    check(w->needsFrame(101) && !w->needsFrame(100 + Show::kRest + 1), "and it rests again afterwards");
    png(*s, out + "/wall.png");
    check(w->preview() && !w->preview()->hidden(), "a small preview shows while they run");
    app->frame().cmds.run("view.visualsPreview");
    check(w->preview()->hidden(), "the preview can be turned off");
    app->frame().cmds.run("view.visualsPreview");
    app->frame().cmds.run("view.visuals");
    check(!w->on() && !host.wall, "the command closes it");
    check(w->preview()->hidden(), "and the preview goes");
    host.second = false;
    app->screenMaybeChanged();
    host.second = true;
    app->screenMaybeChanged();
    settle(.3);
    check(!w->on(), "a new screen only asks");
  }
  std::printf("%s\n", gFails ? "FAILED" : "all ok");
  return gFails ? 1 : 0;
}
