// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: video/ (frames.h, film.h) on films that ffmpeg makes here. Without ffmpeg there is nothing to check: skipped.
//   fortuan_native_video_frames_test --out DIR [--only NAME]
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <random>
#include <thread>

#include "include/core/SkPixmap.h"
#include "video/film.h"
#include "video/frames_in.h"

#if defined(__linux__)
#include <cerrno>
#include <sys/wait.h>
#endif

using namespace fn::video;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {
int gFails = 0;
std::string gOnly;
fs::path gOut;

void check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  std::fflush(stdout);
  if (!ok) ++gFails;
}
std::string F(const char* f, double a, double b = 0, double c = 0) { char t[200]; std::snprintf(t, sizeof t, f, a, b, c); return t; }
bool part(const char* n) { return gOnly.empty() || gOnly == n; }
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
std::string U(const fs::path& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }

bool shell(const std::string& line) {
#if defined(_WIN32)
  return std::system(("\"" + line + " > nul 2>&1\"").c_str()) == 0;
#else
  return std::system((line + " > /dev/null 2>&1").c_str()) == 0;
#endif
}
// the film is made once
std::string film(const std::string& name, const std::string& args) {
  const fs::path p = gOut / fs::path(std::u8string(name.begin(), name.end()));
  if (!fs::exists(p) && !shell("ffmpeg -nostdin -y -v error " + args + " \"" + p.string() + "\"")) {
    std::error_code ec;
    fs::remove(p, ec);
    std::printf("note this ffmpeg cannot make %s\n", name.c_str());
    return "";
  }
  return U(p);
}

// every frame has its number at its top edge: 16 blocks, white = 1, the first is the lowest bit
const std::string kNumber = "geq=lum='if(lt(Y,20),16+219*mod(floor(N/pow(2,floor(X*16/W))),2),lum(X,Y))':cb='if(lt(Y,10),128,cb(X,Y))':cr='if(lt(Y,10),128,cr(X,Y))'";
int number(const uint8_t* px, int w, int h, size_t row, int turned = 0) {
  int n = 0;
  for (int i = 0; i < 16; ++i) {
    int x = (int)((i + 0.5) * w / 16), y = h * 8 / 180;
    if (turned == 1) { x = w * 8 / 180; y = h - 1 - (int)((i + 0.5) * h / 16); }  // a quarter to the left: the top edge is on the left
    if (px[y * row + x * 4 + 1] > 127) n |= 1 << i;
  }
  return n;
}
int number(const Frame& f, int turned = 0) { return f.w < 32 ? -1 : number(f.rgba.data(), f.w, f.h, (size_t)f.w * 4, turned); }
int number(const sk_sp<SkImage>& i) {
  SkPixmap p;
  return i && i->peekPixels(&p) ? number((const uint8_t*)p.addr(), p.width(), p.height(), p.rowBytes()) : -1;
}

std::unique_ptr<Source> open(const std::string& p) {
  std::string err;
  auto s = openVideo(p, err);
#if !defined(__linux__)
  // no computer opens everything by itself
  const bool rare = p.find(".mkv") != std::string::npos || p.find(".ts") != std::string::npos || p.find("b25.mov") != std::string::npos;
  if (!s && rare) { std::printf("note %s: %s\n", p.substr(p.find_last_of("/\\") + 1).c_str(), err.c_str()); return s; }
#endif
  check(s != nullptr, "opens " + p.substr(p.find_last_of("/\\") + 1) + (err.empty() ? "" : ": " + err));
  return s;
}

void exact(const std::string& name, const std::string& p, double fps, int frames, int w, int h, bool sound, const char* codec, int turned = 0) {
  if (p.empty()) return;
  auto s = open(p);
  if (!s) return;
  const Info i = s->info();
  check(std::fabs(i.fps - fps) < 1e-6, name + F(": %.4f frames a second", i.fps));
  check(std::fabs(i.dur - frames / fps) < 0.6 / fps, name + F(": %.3f s long (%.3f)", i.dur, frames / fps));
  check(i.w == w && i.h == h, name + F(": %g x %g", i.w, i.h));
  check(i.sound == sound, name + (sound ? ": with sound" : ": without sound"));
  check(!codec || i.codec == codec, name + ": " + i.codec);
  std::mt19937 rnd(7);
  int bad = 0, first = -1;
  Frame f;
  const auto t0 = Clock::now();
  for (int k = 0; k < 24; ++k) {
    const int n = k == 0 ? 0 : k == 1 ? frames - 1 : (int)(rnd() % (unsigned)frames);
    const double at = (n + (k % 3) * 0.45) / fps;  // at its start, and in the middle of it
    if (!s->frame(at, 4096, 4096, f) || number(f, turned) != n || std::fabs(f.at - n / fps) > 0.0011) { ++bad; if (first < 0) first = n; }
  }
  check(!bad, name + F(": exact after seeks (%g wrong, first %g; %.0f ms each)", bad, first, since(t0) * 1000 / 24));
  bad = 0;
  double t = 0;
  for (int n = 0; n < frames; ++n) {
    if (!s->frame(t, 160, 160, f) || number(f, turned) != n || f.w > 160 || f.h > 160) { ++bad; if (bad == 1) first = n; }
    t = f.at + f.len;
  }
  check(!bad, name + F(": all frames in a row (%g wrong, first %g)", bad, first));
  check(!s->frame(t + 0.01, 160, 160, f) && !s->frame(-1, 160, 160, f), name + ": none after the end or before the start");
}

double clickAt(const std::vector<float>& v, double rate) {
  for (size_t i = 0; i < v.size(); ++i) if (std::fabs(v[i]) > 0.3f) return (double)i / rate;
  return -1;
}

struct Player {  // what the app does: wake, then pump
  std::mutex m;
  std::condition_variable cv;
  bool woken = false;
  Film film;
  explicit Player(const std::string& p) : film(p, [this] { { std::lock_guard<std::mutex> g(m); woken = true; } cv.notify_one(); }) {}
  bool until(const std::function<bool()>& f, double sec = 30) {
    const auto end = Clock::now() + std::chrono::duration<double>(sec);
    while (!f()) {
      std::unique_lock<std::mutex> g(m);
      if (!cv.wait_until(g, end, [&] { return woken; })) return false;
      woken = false;
      g.unlock();
      film.pump();
    }
    return true;
  }
};

std::vector<Cut> cutsOf(const std::string& p) {
  Player P(p);
  P.film.findCuts();
  check(P.until([&] { return P.film.cutsProgress() >= 1; }, 60), "cuts of " + p.substr(p.find_last_of("/\\") + 1) + " searched");
  auto c = P.film.cuts();
  for (auto& x : c) std::printf("     cut at %.3f, %.2f sure\n", x.at, x.strength);
  return c;
}
}  // namespace

int main(int argc, char** argv) {
  gOut = "video-frames-out";
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--out") gOut = argv[++i];
    else if (std::string(argv[i]) == "--only") gOnly = argv[++i];
  }
  check(isVideoFile("/a/Trailer v2.MOV") && isVideoFile("x.mp4") && !isVideoFile("mp4") && !isVideoFile("a.mp4/b") && !isVideoFile("a.wav"), "endings");
  check(timecodeSeconds(86400, 24, false) == 3600 && std::fabs(timecodeSeconds(107892, 30, true) - 3600) < 1e-9 &&
            std::fabs(timecodeSeconds(1800, 30, true) - (60 + 2 / 30.)) < 1e-9 && std::fabs(timecodeSeconds(3600, 60, true) - (60 + 4 / 60.)) < 1e-9, "timecode labels");
  {
    // 3 x 2 pixels, rows from the bottom up, turned to the right
    const uint8_t px[24] = {0, 0, 40, 0, 0, 0, 50, 0, 0, 0, 60, 0, 0, 0, 10, 0, 0, 0, 20, 0, 0, 0, 30, 0};
    Frame f;
    takeBgra(px + 12, -12, 3, 2, 1, 2, 3, f);
    check(f.rgba[0] == 40 && f.rgba[4] == 10 && f.rgba[8] == 50 && f.rgba[20] == 30 && f.rgba[3] == 255, "turned to the right");
    takeBgra(px + 12, -12, 3, 2, 3, 2, 3, f);
    check(f.rgba[0] == 30 && f.rgba[4] == 60 && f.rgba[16] == 10 && f.rgba[20] == 40, "turned to the left");
    takeBgra(px + 12, -12, 3, 2, 2, 3, 2, f);
    check(f.rgba[0] == 60 && f.rgba[20] == 10, "upside down");
    takeBgra(px + 12, -12, 3, 2, 0, 1, 1, f);
    check(f.rgba[0] == 35, "made smaller");
    Laid a;
    a.rate = 1000;
    const std::vector<float> ones(100, 1.f);
    a.add(ones.data(), 100, 1, -0.05);
    a.add(ones.data(), 100, 1, 0.0505);
    a.add(ones.data(), 100, 1, 0.5);
    check(a.L.size() == 600 && a.L[0] == 1 && a.L[149] == 1 && a.L[150] == 0 && a.L[499] == 0 && a.L[500] == 1 && a.R.empty(), "sound laid down by its times");
  }
  if (!shell("ffmpeg -version")) {
    std::printf("skipped: no ffmpeg on this machine\n");
    return gFails ? 1 : 0;
  }
  std::error_code ec;
  fs::remove_all(gOut, ec);
  fs::create_directories(gOut);
  const std::string x264 = " -c:v libx264 -preset fast -pix_fmt yuv420p ";
  const auto src = [&](const char* rate, const char* sec) { return std::string("-f lavfi -i \"testsrc2=s=320x180:r=") + rate + ":d=" + sec + "," + kNumber + "\" "; };
  const std::string click = "-f lavfi -i \"aevalsrc='if(between(t,1.5,1.51),0.9,0)|if(between(t,2,2.01),0.9,0)':s=48000:d=4\" ";

  const std::string a = film("a \xc3\xa9 24.mp4", src("24000/1001", "12") + click + x264 + "-bf 3 -g 250 -c:a aac");
#if defined(_WIN32)
  if (std::string err; !a.empty() && !openVideo(a, err) && err.find("Media Foundation") != std::string::npos) {
    std::printf("skipped: %s\n", err.c_str());  // a Windows Server without it
    return gFails ? 1 : 0;
  }
#endif
  if (part("exact")) {
    exact("23.976", a, 24000 / 1001., 288, 320, 180, true, "H.264");
    exact("25", film("b25.mov", src("25", "4") + click + "-c:v prores_ks -profile:v 3 -pix_fmt yuv422p10le -c:a pcm_s16le -timecode 01:00:00:12"), 25, 100, 320, 180, true, "ProRes 422 HQ");
    exact("30", film("c30.mp4", src("30", "10") + x264 + "-bf 2 -g 60"), 30, 300, 320, 180, false, "H.264");
    exact("29.97 mkv", film("d2997.mkv", src("30000/1001", "6") + x264 + "-bf 3 -g 120"), 30000 / 1001., 180, 320, 180, false, "H.264");
    exact("ts", film("e25.ts", src("25", "8") + x264 + "-bf 2 -g 50"), 25, 200, 320, 180, false, "H.264");
    std::string turned = a.empty() ? "" : film("turned.mp4", "-display_rotation 90 -i \"" + (gOut / fs::path(std::u8string(u8"a \u00e9 24.mp4"))).string() + "\" -an -c copy");
    exact("turned", turned, 24000 / 1001., 288, 180, 320, false, "H.264", 1);
  }
  if (part("held")) {  // a rate that changes, as phones and screen recorders write it: 29 stays for a while
    const std::string p = film("held.mp4", "-f lavfi -i \"testsrc2=s=320x180:r=25:d=4," + kNumber + ",select='not(between(n,30,70))'\" -vsync vfr" + x264 + "-bf 2");
    if (auto s = p.empty() ? nullptr : open(p)) {
      bool ok = true;
      Frame f;
      for (int n : {5, 29, 40, 60, 70, 71, 72, 90, 30, 28, 80, 81, 82})
        ok = s->frame((n + 0.3) / 25, 320, 180, f) && number(f) == (n >= 30 && n <= 70 ? 29 : n) && ok;
      check(ok, "a frame that is held is shown until the next one");
    }
  }
  if (part("tc")) {
    const struct { const char *name, *args, *rate; double tc; } k[] = {{"tc25.mov", "-timecode 01:00:00:12", "25", 3600 + 12 / 25.}, {"tc24.mov", "-timecode 10:00:00:12", "24000/1001", 36000.5},
                                                                     {"tcdrop.mov", "-timecode \"00:10:00;02\"", "30000/1001", 600 + 2 / 30.}};
    for (auto& q : k) {
      const std::string p = film(q.name, src(q.rate, "1") + x264 + q.args);
      if (p.empty()) continue;
      if (auto s = open(p)) check(std::fabs(s->info().tc - q.tc) < 1e-6, std::string(q.name) + F(": timecode %.4f", s->info().tc));
      const MovFacts m = movFacts(p);
      check(std::fabs(m.tc - q.tc) < 1e-6 && std::fabs(m.dur - 1) < 0.05, std::string(q.name) + F(": out of the file itself %.4f, %.3f s long", m.tc, m.dur));
    }
  }
  if (part("sound")) {
    if (const MovFacts m = movFacts(a); !a.empty())
      check(m.sounds.size() == 1 && std::fabs(m.picture.skip - 2002 / 24000.) < 1e-4 && std::fabs(m.sounds[0].skip - 1024 / 48000.) < 1e-4, F("edits: %.4f and %.4f left out", m.picture.skip, m.sounds.empty() ? -1 : m.sounds[0].skip));
    const std::string pcm = film("pcm.mov", src("25", "4") + click + x264 + "-c:a pcm_s16le");
    const std::string late = film("late.mov", src("25", "4") + "-itsoffset 0.5 " + click + x264 + "-c:a pcm_s16le");
    const std::string two = film("two.mov", src("25", "4") + click + "-filter_complex \"[1:a]channelsplit[l][r]\" -map 0:v -map \"[l]\" -map \"[r]\"" + x264 + "-c:a pcm_s16le");
    const std::string six = film("six.mov", src("25", "4") + "-f lavfi -i \"aevalsrc=0|0|if(between(t\\,1.5\\,1.51)\\,0.9\\,0)|0|0|0:c=5.1:s=48000:d=4\" " + x264 + "-c:a pcm_s16le");
    if (const MovFacts m = movFacts(late); !late.empty()) check(m.sounds.size() == 1 && std::fabs(m.sounds[0].wait - 0.5) < 0.002, "edits: half a second to wait");
    for (const auto& [name, p, l, r, tight] : {std::tuple{"pcm", pcm, 1.5, 2., 0.0005}, {"late by half a second", late, 2., 2.5, 0.0005}, {"two mono tracks", two, 1.5, 2., 0.0005},
                                               {"5.1, speech in the centre", six, 1.5, 1.5, 0.002}, {"aac", a, 1.5, 2., 0.003}}) {
      if (p.empty()) continue;
      auto s = open(p);
      if (!s) continue;
      std::vector<float> L, R;
      double hz = 0;
      std::string err;
      const bool read = s->sound(L, R, hz, nullptr, err);
      check(read && hz == 48000 && L.size() == R.size(), std::string(name) + ": sound read " + err);
      check(std::fabs(L.size() / 48000. - (l > 1.9 ? 4.5 : 4)) < 0.05, std::string(name) + F(": %.3f s of sound", L.size() / 48000.));
      check(std::fabs(clickAt(L, 48000) - l) < tight && std::fabs(clickAt(R, 48000) - r) < tight, std::string(name) + F(": clicks at %.4f and %.4f", clickAt(L, 48000), clickAt(R, 48000)));
    }
    if (const std::string c = film("c30.mp4", src("30", "10") + x264 + "-bf 2 -g 60"); !c.empty()) {
      auto s = open(c);
      std::vector<float> L, R;
      double hz = 0;
      std::string err;
      const bool none = s && !s->sound(L, R, hz, nullptr, err);
      check(none && !err.empty(), "no sound: " + err);
    }
  }
  if (part("cuts")) {
    // 1.0, 2.2, 3.0, 4.6 and a flash at 5.4
    const std::string cut = film("cuts.mp4",
        "-f lavfi -i testsrc2=s=320x180:r=25:d=1 -f lavfi -i mandelbrot=s=320x180:r=25 -f lavfi -i smptebars=s=320x180:r=25:d=0.8 -f lavfi -i testsrc=s=320x180:r=25:d=1.6 -f lavfi -i life=s=320x180:r=25:mold=10:ratio=0.3:death_color=#803010:life_color=#e0c040:seed=3 "
        "-filter_complex \"[1]trim=duration=1.2[b];[4]trim=duration=2,drawbox=enable='between(n,20,21)':color=white:t=fill[e];[0]setsar=1[a];[b]setsar=1[b1];[2]setsar=1[c];[3]setsar=1[d];[e]setsar=1[e1];[a][b1][c][d][e1]concat=n=5\"" + x264);
    if (!cut.empty()) {
      const auto c = cutsOf(cut);
      const double want[] = {1, 2.2, 3, 4.6};
      bool ok = c.size() == 4;
      for (size_t i = 0; ok && i < 4; ++i) ok = std::fabs(c[i].at - want[i]) < 0.0405;
      check(ok, F("hard cuts found, the flash is none (%g)", c.size()));
    }
    const std::string fade = film("fade.mp4", "-f lavfi -i testsrc2=s=320x180:r=25:d=8 -f lavfi -i smptebars=s=320x180:r=25:d=8 -filter_complex \"[0]fade=out:st=1:d=1.5[a];[a]fade=in:st=3:d=1.5[b];[b][1]xfade=duration=1:offset=5.5\"" + x264);
    if (!fade.empty()) check(cutsOf(fade).empty(), "no cut in slow fades");
    const std::string dark = film("dark.mp4", "-f lavfi -i mandelbrot=s=1280x720:r=24:start_scale=0.4 -t 4 -vf \"crop=320:180:x='if(lt(n,50),420,700)+n':y='if(lt(n,50),200,330)',lutyuv=y='16+(val-16)*0.35':u='128+(val-128)*0.4':v='128+(val-128)*0.4',noise=alls=12:allf=t\"" + x264);
    if (!dark.empty()) { const auto c = cutsOf(dark); check(c.size() == 1 && std::fabs(c[0].at - 50 / 24.) < 0.0425, "a cut between two dark, grainy pictures"); }
    const std::string fast = film("fast.mp4", "-f lavfi -i mandelbrot=s=1280x720:r=25:start_scale=0.3 -t 4 -vf \"crop=320:180:x='480+440*sin(n/4)':y='270+200*cos(n/5)'\"" + x264);
    if (!fast.empty()) check(cutsOf(fast).empty(), "no cut in fast movement");
    const std::string twos = film("twos.mp4", "-f lavfi -i mandelbrot=s=1280x720:r=12:start_scale=0.3 -t 4 -vf \"crop=320:180:x='480+440*sin(n/4)':y='270+200*cos(n/5)',fps=60\"" + x264);
    if (!twos.empty()) check(cutsOf(twos).empty(), "nor in movement that repeats its frames");
  }
  if (part("film") && !a.empty()) {
    const double fps = 24000 / 1001.;
    {
      Player P(a);
      bool ready = false;
      P.film.onReady = [&] { ready = true; };
      check(P.until([&] { return ready; }) && P.film.ready() && P.film.error().empty(), "Film: read");
      check(P.film.now(0) == nullptr && P.film.shownAt() == -1, "Film: nothing before it was asked for");
      P.film.want(5, false, 320, 180);
      check(P.until([&] { return number(P.film.now(5)) == 119; }), "Film: the frame at 5 s");
      check(P.film.shown(5.0) && std::fabs(P.film.shownAt() - 119 / fps) < 0.002, "Film: shown");
      // playing, at the speed of the clock
      int late = 0, all = 0, wrong = 0;
      const auto t0 = Clock::now();
      for (double t; (t = since(t0)) < 4;) {
        P.film.want(1 + t, true, 320, 180);
        const int n = number(P.film.now(1 + t)), w = (int)std::floor((1 + t + 0.001) * fps);
        if (t > 0.6) { ++all; if (n < w) ++late; if (n > w) ++wrong; }
        P.film.pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
      }
      check(!wrong && late * 4 < all, F("Film: plays (%g looks, %g late, %g ahead)", all, late, wrong));
      // back to the start of a loop while it plays
      P.film.want(2, true, 320, 180);
      check(P.film.now(2) != nullptr && P.until([&] { return number(P.film.now(2)) == 47; }), "Film: back in a loop");
      // a storm of places: the last one comes soon
      std::mt19937 rnd(3);
      for (int k = 0; k < 400; ++k) { P.film.want((rnd() % 11000) / 1000., false, 320, 180); if (k % 10 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
      P.film.want(3.3, false, 320, 180);
      const auto t1 = Clock::now();
      const bool there = P.until([&] { return number(P.film.now(3.3)) == 79; });
      check(there && since(t1) < 3, F("Film: scrubbed, the last place after %.0f ms", since(t1) * 1000));
      // the strip
      const auto all12 = [&] { int n = 0; for (int k = 0; k < 12; ++k) n += number(P.film.thumb(k, 48)) == (int)std::floor((k + 0.001) * fps); return n == 12; };
      int strips = 0;
      P.film.onStrip = [&] { ++strips; };
      const auto t2 = Clock::now();
      const bool strip = P.until(all12);
      check(strip && strips > 0, F("Film: strip of 12 pictures in %.0f ms", since(t2) * 1000));
      Film::Sound snd;
      bool heard = false;
      P.film.readSound([&](Film::Sound&& s) { snd = std::move(s); heard = true; });
      check(P.until([&] { return heard; }) && std::fabs(clickAt(snd.L, snd.rate) - 1.5) < 0.003, "Film: sound");
      P.film.rest(true);
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
#if defined(__linux__)
      check(waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD, "Film: at rest no program is left");
#endif
      P.film.rest(false);
      P.film.want(7, false, 640, 360);
      check(P.until([&] { return number(P.film.now(7)) == 167; }), "Film: on after a rest");
    }
    {
      Player P(U(gOut / "none.mp4"));
      std::string heard;
      P.film.readSound([&](Film::Sound&& s) { heard = s.err; });
      const bool told = P.until([&] { return !P.film.error().empty() && !heard.empty(); });
      check(told && !P.film.ready(), "Film: a file that is not there: " + P.film.error());
    }
    const std::string big = film("big.mp4", "-f lavfi -i testsrc2=s=1920x1080:r=25:d=20 " + click + "-c:v libx264 -preset ultrafast -pix_fmt yuv420p -g 500 -c:a aac");
    double worst = 0;
    for (int ms : {0, 3, 30, 60, 120, 200, 300, 500}) {
      auto P = std::make_unique<Player>(big.empty() ? a : big);
      P->film.findCuts();
      P->film.readSound([](Film::Sound&&) {});
      P->until([&] { return P->film.ready() || ms < 30; });
      P->film.want(18, false, 1920, 1080);
      for (int k = 0; k < 18; ++k) P->film.thumb(k, 64);
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
      const auto t = Clock::now();
      P.reset();
      worst = std::max(worst, since(t));
    }
    check(worst < 2, F("Film: closed in the middle of it all within %.0f ms", worst * 1000));
  }
#if defined(__linux__)
  check(waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD, "no program is left behind");
#endif
  std::printf(gFails ? "%d FAILED\n" : "all good\n", gFails);
  return gFails ? 1 : 0;
}
