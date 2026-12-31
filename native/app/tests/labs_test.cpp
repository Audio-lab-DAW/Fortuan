// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: a Lab's sound (labs/lab_mixer.h) and its synced folder (labs/lab_folder.h).
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <chrono>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "frame/json.h"
#include "labs/lab_desk.h"
#include "labs/lab_folder.h"
#include "labs/lab_mixer.h"

using fn::frame::Json;
using namespace fn::labs;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

static void go(LabMixer& m, const char* t) { bool ok = false; Json j = Json::parse(t, &ok); CHECK(ok); m.order(j); }

// The real page in a real browser (tools/native-app/labs_page_check.mjs): its words in, the script for it out, the sound to a file.
static int page(const std::string& dir, const std::string& id, const std::string& wav) {
  std::mutex mx;
  Render pull;
  double rate = 48000;
  bool over = false;
  LabDesk k(dir, id, true, {[&](double r, Render f, std::function<void(double)> done, std::function<void()>) { std::fprintf(stderr, "output %.0f\n", r); pull = std::move(f); rate = r; done(r); }, [&] { pull = nullptr; }});
  std::thread sound([&] {
    std::ofstream f(wav, std::ios::binary);
    std::vector<float> L(512), R(512);
    auto next = std::chrono::steady_clock::now();
    for (;;) {
      {
        std::lock_guard g(mx);
        if (over) return;
        if (pull) {
          pull(L.data(), R.data(), 512);
          f.write((const char*)L.data(), 512 * 4);
        }
      }
      next += std::chrono::microseconds((int64_t)(512e6 / rate));
      std::this_thread::sleep_until(next);
    }
  });
  std::thread ticks([&] {
    for (;;) {
      {
        std::lock_guard g(mx);
        if (over) return;
        for (auto& s : k.tick()) std::cout << s << "\n" << std::flush;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
  });
  for (std::string s; std::getline(std::cin, s);) { std::lock_guard g(mx); k.message(s); }
  { std::lock_guard g(mx); over = true; }
  sound.join();
  ticks.join();
  return 0;
}

int main(int argc, char** argv) {
  if (argc == 5 && std::string(argv[1]) == "--page") return page(argv[2], argv[3], argv[4]);
  {  // two versions on one clock, unchanged to the bit, one at full level and one silent
    LabMixer m(96000);
    std::vector<float> a(96000), b(96000), L(4096), R(4096);
    for (size_t i = 0; i < a.size(); ++i) { a[i] = std::sin(i * 0.05f) * 0.5f; b[i] = -a[i] * 0.3f; }
    go(m, R"([["b",1,1,96000,96000],["b",2,1,96000,96000],["g",10,0],["g",11,0],["v",10,3,1,0,0],["v",11,3,0,0,0]])");
    CHECK(m.chunk(1, 0, 0, a.data(), a.size()));
    CHECK(m.chunk(2, 0, 0, b.data(), b.size()));
    CHECK(!m.chunk(1, 0, 1, a.data(), a.size()));
    CHECK(!m.chunk(1, 1, 0, a.data(), 4));
    m.render(L.data(), R.data(), 2000);  // the clock runs on: the start asked for is already past
    go(m, R"([["s",20,1,10,0.01,0,false,0,0],["s",21,2,11,0.01,0,false,0,0]])");
    m.render(L.data(), R.data(), 4096);
    int off = 0;
    for (int i = 0; i < 4096; ++i) off += L[i] != a[i] || R[i] != a[i];
    CHECK(off == 0);
    CHECK(std::abs(m.poll().time - (0.01 + 4096 / 96000.0)) < 1e-9);  // the page's clock was held, not the sound cut
    go(m, R"([["v",10,3,0,0,0],["v",11,3,1,0,0]])");
    m.render(L.data(), R.data(), 4096);
    off = 0;
    for (int i = 0; i < 4096; ++i) off += L[i] != b[4096 + i];
    CHECK(off == 0);
  }
  {  // loop to the sample, a planned stop, the end is told once, places are used again
    LabMixer m(48000);
    std::vector<float> a(1000), L(6000), R(6000);
    for (int i = 0; i < 1000; ++i) a[i] = (float)i;
    go(m, R"([["b",1,1,1000,48000]])");
    CHECK(m.chunk(1, 0, 0, a.data(), 1000));
    go(m, R"([["s",2,1,0,0,0,true,0.0041666667,0.0104166667],["e",2,0.1]])");  // 200 to 500, until 4800
    m.render(L.data(), R.data(), 6000);
    int off = 0;
    for (int i = 0; i < 4800; ++i) off += L[i] != (float)(i < 500 ? i : 200 + (i - 500) % 300);
    for (int i = 4800; i < 6000; ++i) off += L[i] != 0;
    CHECK(off == 0);
    auto t = m.poll();
    CHECK(t.ended.size() == 1 && t.ended[0] == 2);
    CHECK(m.poll().ended.empty());
    int ended = 0;
    for (int k = 0; k < 600; ++k) {  // more than there are places
      go(m, ("[[\"g\"," + std::to_string(5000 + k) + ",0],[\"s\"," + std::to_string(100 + k) + ",1," + std::to_string(5000 + k) + ",0,0,false,0,0]]").c_str());
      m.render(L.data(), R.data(), 1200);
      CHECK(L[999] == 999);
      ended += (int)m.poll().ended.size();
      go(m, ("[[\"fg\"," + std::to_string(5000 + k) + "]]").c_str());
    }
    CHECK(ended == 600);
    go(m, R"([["s",9000,1,0,0,0,true,0,0]])");
    m.render(L.data(), R.data(), 100);
    go(m, R"([["fb",1]])");  // gone while it plays: silence, no crash
    m.render(L.data(), R.data(), 100);
    CHECK(L[50] == 0 && m.poll().ended.size() == 1);
  }
  {  // ramps: up in a line, taken away again, towards a value; a volume into a volume
    LabMixer m(48000);
    std::vector<float> one(48000, 1.f), L(4800), R(4800);
    go(m, R"([["b",1,1,48000,48000],["g",2,-1],["g",3,-1],["r",2,0],["r",3,2],["v",2,3,0.5,0,0],["v",3,0,0,0,0],["v",3,1,1,0.01,0]])");
    m.chunk(1, 0, 0, one.data(), one.size());
    go(m, R"([["s",4,1,3,0,0,false,0,0]])");
    m.render(L.data(), R.data(), 4800);
    CHECK(std::abs(L[240] - 0.25f) < 0.002f && L[480] == 0.5f && L[4799] == 0.5f);
    go(m, R"([["v",3,2,0,0.1,0.004]])");
    m.render(L.data(), R.data(), 4800);
    CHECK(std::abs(L[192] - 0.5f * std::exp(-1.f)) < 0.003f && L[4000] < 1e-4f);
  }
  {
    std::vector<float> f;
    CHECK(floatsFrom64("AACAPwAAAMA=", f) && f.size() == 2 && f[0] == 1.f && f[1] == -2.f);
    CHECK(!floatsFrom64("AAC*", f));
  }
  {  // the folder
    namespace fs = std::filesystem;
    const fs::path d = fs::temp_directory_path() / "fn-labs-test";
    fs::remove_all(d);
    LabFolder l(d.string(), "sound");
    CHECK(!l.ready() && l.in().empty() && l.out().empty() && l.linkAge() < 0);
    fs::create_directories(d / "labs/sound/site");
    std::ofstream(d / "labs/sound/site/index.html") << "x";
    CHECK(l.ready());
    CHECK(l.changed() && !l.changed());
    CHECK(l.put("{\"a\":1}") && l.put("{\"a\":2}"));
    auto o = l.out();
    CHECK(o.size() == 2 && o[0] == "{\"a\":1}" && o[1] == "{\"a\":2}");
    CHECK(l.changed());
    CHECK(l.file("/s/a.mp3") == d.string() + "/labs/sound/site/s/a.mp3");
    CHECK(l.file("/../in.json").empty() && l.file("a/../../b").empty() && l.file("a//b").empty() && l.file("C:/x").empty());
    CHECK(LabFolder::mime("s/a.flac") == "audio/flac");
    fs::remove_all(d);
  }
  {  // a whole Lab: what the page says, the output taken at its rate, another rate, a pick kept
    namespace fs = std::filesystem;
    const fs::path d = fs::temp_directory_path() / "fn-labs-desk";
    fs::remove_all(d);
    Render pull;
    double asked = 0, real = 48000;
    int gave = 0;
    std::function<void(double)> say;
    std::function<void()> over;
    LabDesk k(d.string(), "sound", true, {[&](double r, Render f, std::function<void(double)> done, std::function<void()> ended) { asked = r; pull = std::move(f); say = done; over = std::move(ended); }, [&] { ++gave; pull = nullptr; }});
    CHECK(k.tick().empty());
    k.message(R"({"hello":1})");
    auto js = k.tick();
    CHECK(js.size() == 1 && js[0] == "__lab.data(\"\",[])");
    k.message(R"({"put":"{\"path\":\"ratings/a\"}"})");
    bool told = false;
    for (int i = 0; i < 40; ++i) for (auto& s : k.tick()) told |= s.find("ratings/a") != std::string::npos;
    CHECK(told);
    k.message(R"({"open":1,"rate":48000})");
    k.message(R"({"open":2,"rate":96000})");
    k.message(R"({"c":1,"ops":"[[\"b\",5,1,2,48000]]"})");
    k.message(R"({"c":1,"b":5,"ch":0,"at":0,"v":"AACAPwAAAMA="})");
    CHECK(asked == 0);
    k.message(R"({"c":1,"ops":"[[\"s\",6,5,0,0,0,false,0,0]]"})");
    CHECK(asked == 48000 && k.sounding());
    float L[512], R[512];
    pull(L, R, 4);
    CHECK(L[0] == 0 && k.tick()[0].find("(1,0.000000,[])") != std::string::npos);  // silent, and its clock stands, until the output has said its rate
    say(real);
    pull(L, R, 4);
    CHECK(L[0] == 1 && L[1] == -2 && L[2] == 0);
    js = k.tick();
    CHECK(js.size() == 1 && js[0].find("[6])") != std::string::npos);
    // 96 kHz on an output that runs at 48 kHz: a 1 kHz tone comes out as the same tone
    std::string v;
    LabMixer tone(96000);
    std::vector<float> a(96000);
    for (size_t i = 0; i < a.size(); ++i) a[i] = (float)std::sin(2 * 3.14159265358979323846 * 1000 * i / 96000.0);
    go(tone, R"([["b",1,1,96000,96000]])");
    tone.chunk(1, 0, 0, a.data(), a.size());
    go(tone, R"([["s",2,1,0,0,0,false,0,0]])");
    RateFeed f;
    f.set(96000, 48000);
    std::vector<float> l(20000), r(20000);
    for (int i = 0; i < 20000; i += 500) f.render(tone, &l[i], &r[i], 500);
    double err = 0;
    for (int i = 1000; i < 19000; ++i) err = std::max(err, std::abs(l[i] - std::sin(2 * 3.14159265358979323846 * 1000 * (2.0 * i + 31) / 96000.0)));
    CHECK(err < 1e-4);
    k.message(R"({"c":2,"ops":"[[\"b\",7,1,9,96000],[\"s\",8,7,0,0,0,false,0,0]]"})");
    CHECK(asked == 96000 && gave == 0);  // another rate: taken again, not given back between
    say(96000);
    over();  // the song plays
    CHECK(!k.sounding());
    asked = 0;
    k.front();
    CHECK(k.sounding() && asked == 96000 && gave == 0);
    say(96000);
    k.message(R"({"close":2})");
    pull(L, R, 512); pull(L, R, 512);
    k.tick();
    k.message("nonsense");
    fs::remove_all(d);
  }
  std::printf(bad ? "labs: %d FAILED\n" : "labs: all passed\n", bad);
  return bad ? 1 : 0;
}
