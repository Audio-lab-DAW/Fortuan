// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the Sound seal (docs/sound-seal.md) in the whole app with the real 421Thalamus: made after a save, compared after the
// song is opened on another computer, left out once the song was changed; and the seal's own arithmetic (dsp/al_seal.h).
//   fortuan_native_seal_test --out DIR     (exit 0 = every check passed)
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

#include "arrange/arrange.h"
#include "core/app_core.h"
#include "core/ui/widgets.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"
#include "json.h"
#include "platform/fontmgr.h"
#include "rest/seal.h"
#include "song/engine.h"
#include "song/song.h"

using namespace fn;
namespace fs = std::filesystem;

namespace {
int gChecks = 0, gFails = 0;
void check(bool ok, const std::string& what) {
  ++gChecks;
  if (!ok) ++gFails;
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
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
  sk_sp<SkSurface> surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(1280, 820, SkColorSpace::MakeSRGB()));
  const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  float top = 0;
  explicit Rig(const std::string& dir) {
    fs::create_directories(dir);
    host.dir = dir;
    app = std::make_unique<AppCore>(host, 50, false);
    app->showArrangement(true);
  }
  ~Rig() { app->frame().shutdown(); }
  double now() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
  bool until(double most, const std::function<bool()>& f) {  // the app's loop in real time
    top = 0;
    for (const double end = now() + most; now() < end;) {
      app->engineReady();
      app->timeUp();
      if (app->needsFrame(now())) { app->draw(surf->getCanvas(), 1280, 820, 1, now()); app->frameDone({2, -1, 16}); }
      for (auto& v : app->arrangement()->meters()) top = std::max(top, std::max(v.l, v.r));
      if (f && f()) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    return !f;
  }
  bool says(ui::View* v, const std::string& t) {
    if (v->hidden()) return false;
    if (v->describe().find(t) != std::string::npos) return true;
    for (auto& k : v->children()) if (says(k.get(), t)) return true;
    return false;
  }
  bool said(const std::string& t) { for (ui::View* l : app->ui().layers()) if (says(l, t)) return true; return says(app->ui().root(), t); }
};
}  // namespace

// two sounds whose difference is known, and what their seals say it is
void arithmetic() {
  namespace seal = al::seal;
  const int n = 48000;
  double worst = 0;
  auto noise = [](uint32_t& x) { x = x * 1664525u + 1013904223u; return (float)((int32_t)x / 2147483648.0); };
  for (int run = 0; run < 24; ++run) {
    const double under = 20 + 5 * run % 70;
    uint32_t a = 7 + run, b = 99 + run;
    std::vector<float> L(n), R(n), L2(n), R2(n);
    double e = 0, d = 0;
    for (int i = 0; i < n; ++i) {
      L[i] = noise(a) * 0.3f, R[i] = noise(a) * 0.3f;
      L2[i] = L[i] + noise(b) * 0.3f * (float)std::pow(10, -under / 20), R2[i] = R[i];
      e += (double)L[i] * L[i] + (double)R[i] * R[i], d += std::pow((double)L2[i] - L[i], 2);
    }
    seal::Taker x, y, z;
    x.reset(n), y.reset(n), z.reset(n);
    x.take(L.data(), R.data(), n), y.take(L2.data(), R2.data(), n);
    for (int i = 0; i < n; i += 77) z.take(L.data() + i, R.data() + i, std::min(77, n - i));
    const auto &p = x.finish(), &q = y.finish(), &o = z.finish();
    if (!run) check(seal::compare(p, o, n).same, "the size of the blocks makes no difference");
    worst = std::max(worst, std::fabs(seal::compare(p, q, n).rel - 10 * std::log10(d / e)));
  }
  check(worst < 4, "the depth of a null test without the sounds: at most " + std::to_string(worst) + " dB off in 24 tries");
  seal::Seal s, u;
  s.app = "1"; s.frames = n; s.points.resize(3); s.points[1].track = "t"; s.points[1].h[1] = 5;
  const std::string b = seal::pack(s);
  check(seal::unpack(b, u) && u.points.size() == 3 && u.points[1].h[1] == 5 && seal::pack(u) == b, "written and read back");
  bool safe = true;
  for (size_t k = 0; k < b.size(); k += 13) safe = safe && !seal::unpack(b.substr(0, k), u);
  check(safe, "a seal that was cut short is refused");
}

int main(int argc, char** argv) {
  std::string out = "seal-out";
  for (int i = 1; i + 1 < argc; ++i) if (std::string(argv[i]) == "--out") out = argv[++i];
  fs::remove_all(out);
  fs::create_directories(out);
  out = fs::absolute(out).string();
  arithmetic();
  song::useThalamus(argv[0]);
  using rest::Sealer;
  Sealer::quietSec = 0.3;
  Sealer::openSec = 0.2;
  const std::string file = out + "/song.421";
  std::string notes, er;
  for (int i = 0; i < 16; ++i) notes += std::string(i ? "," : "") + "{\"p\":" + std::to_string(48 + i % 5) + ",\"s\":" + std::to_string(i) + ",\"l\":0.9,\"v\":0.9}";
  fm::Value v;
  fm::json::read("{\"bpm\":120,\"tracks\":[{\"id\":\"t1\",\"name\":\"Lead\",\"kind\":\"inst\",\"vol\":0.8,\"pan\":0,\"fx\":[{\"id\":\"f1\",\"type\":\"vdelay\",\"on\":true,\"p\":{}},{\"id\":\"f2\",\"type\":\"chorus\",\"on\":true,\"p\":{}}],"
                 "\"inst\":{\"preset\":\"keys\"},\"clips\":[{\"id\":\"c\",\"name\":\"C\",\"start\":0,\"len\":16,\"off\":0,\"notes\":[" + notes + "]}]}]}", v, er);
  {
    song::Song s;
    s.openValue(v, "Seal");
    check(s.save(file, er) && s.sealBytes().empty(), "a song without a seal is saved " + er);
  }
  auto openIt = [&](Rig& r) {
    const bool ok = r.app->openSong(file);
    r.until(20, [&] { return !r.app->arrangement()->engine().loading(); });
    return ok;
  };
  {
    Rig r(out + "/a");
    check(openIt(r), "opened");
    song::Song* S = r.app->arrangement()->song();
    const auto was = fs::last_write_time(file);
    r.until(2, nullptr);
    check(!r.app->sealer()->made() && fs::last_write_time(file) == was, "a song that was only opened is not written to");
    S->setTrackValue(0, "vol", 0.5, false);
    r.app->arrangement()->edited(true);
    r.until(1, nullptr);
    check(!r.app->sealer()->made(), "an edit makes no seal");
    check(S->save("", er), "saved");
    check(r.until(20, [&] { return r.app->sealer()->made() == 1; }), "its seal is made after the save");
    r.until(1, nullptr);
    check(S->sealed() && !S->dirty() && !S->sealBytes().empty(), "the file has it, and that is no edit");
    std::printf("the seal: %d bytes\n", (int)S->sealBytes().size());
    r.app->sealer()->check();
    check(r.until(20, [&] { return r.app->sealer()->checked() == 1; }) && r.said("Sounds exactly as saved"), "Check sound: exactly as saved");

    al::seal::Seal a, b;  // a device that turned out otherwise, in words
    check(al::seal::unpack(S->sealBytes(), a) && a.points.size() == 5, "points: in, two devices, out, Master");
    check(a.name.size() == 16 && !a.app.empty() && a.points.back().energy() > 0, "it says who made it, and the Master sounds");
    auto say = [&](std::initializer_list<size_t> at, float turn, float lift) {
      b = a;
      for (size_t i : at) {
        b.points[i].h[0] ^= 1;
        for (int k = 8; k < al::seal::kParts; ++k) { b.points[i].ph[k] ^= 1; b.points[i].pw[k] *= lift; }
        const float e = (float)std::sqrt(b.points[i].energy() / al::seal::kK) * turn;
        for (float& x : b.points[i].sk) x += e;
      }
      const auto w = rest::sealWord(a, b, *S);
      std::printf("  %s\n", w.text.c_str());
      return w;
    };
    using W = rest::SealWord;
    check(say({}, 0, 1).kind == W::Exact, "nothing differs");
    check(say({1, 2, 3, 4}, 1e-6f, 1).kind == W::Close, "120 dB under the sound: as saved");
    auto w = say({1, 2, 3, 4}, 0.1f, 1);
    check(w.kind == W::Other && w.text.find("Vector Delay on Lead") != std::string::npos && w.text.find("dB under its sound, from bar 2") != std::string::npos, "the first device that differs is named, and where");
    w = say({2, 3, 4}, 0.3f, 1.5f);
    check(w.text.find("Chorus / Flanger on Lead") != std::string::npos && w.text.find("1.8 dB louder") != std::string::npos, "and by how many dB it is louder");
    b = a;
    b.frames /= 2;
    check(rest::sealWord(a, b, *S).kind == W::Unlike, "another length is not compared");

    S->setTrackValue(0, "vol", 0.4, false);  // changed and saved: the old seal must not stay in the file
    r.app->arrangement()->edited(true);
    r.app->frame().prefs.set("project.seal", frame::Json(false));
    check(S->save("", er), "changed and saved with the switch off");
    song::Song f;
    check(f.open(file, er) && f.sealBytes().empty(), "the old seal is gone from the file");
    r.app->frame().prefs.reset("project.seal");
    check(r.until(20, [&] { return r.app->sealer()->made() == 2; }), "switched on: the new one is made");
    r.until(1, nullptr);
  }
  Sealer::asComputer = "another";
  for (int again = 0; again < 2; ++again) {
    Rig r(out + "/b");
    openIt(r);
    if (!again) {
      r.until(20, [&] { return r.app->sealer()->checked() == 1; });
      check(r.app->sealer()->said() == "Sounds exactly as saved", "opened on another computer: it sounds the same (" + r.app->sealer()->said() + ")");
      check(r.until(3, [&] { return r.said("Sounds exactly as saved"); }), "and the app says so");
    }
    else { r.until(3, nullptr); check(!r.app->sealer()->checked(), "the next time it is known"); }
  }
  Sealer::asVersion = "99.0";
  {
    Rig r(out + "/b");
    openIt(r);
    check(r.until(20, [&] { return r.app->sealer()->checked() == 1; }), "another version looks again");
  }
  std::printf("%d checks, %d failed\n", gChecks, gFails);
  std::fflush(nullptr);
  _Exit(gFails ? 1 : 0);
}
