// Fortuan Native: the whole Mac app with a made-up Push 1 (two virtual CoreMIDI ports): Shift + User, Play, play along, Record, play.
// Reads the Push's screen and lights as the app sends them. No real Push, no real song.
//   clang++ -std=c++20 -fobjc-arc push_app_check.mm -framework CoreMIDI -framework AppKit -o push_app_check
//   push_app_check <Some.app/Contents/MacOS/Some>     (one loop of 120 bpm in "Push songs" of its settings folder)
// The app takes the made-up ports only with FN_TEST_PORTS set (platform/mac/midi_mac.cpp).
#import <AppKit/AppKit.h>
#import <CoreMIDI/CoreMIDI.h>
#include <spawn.h>
#include <sys/wait.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

extern char** environ;
using Clock = std::chrono::steady_clock;
static std::mutex gM;
static std::string gLine[4], gHead[4];
static long gLights = 0, gBtn[128] = {};  // pads lit; how often each button's light changed
static std::vector<std::pair<int, Clock::time_point>> gPads;  // which pad was lit, when
static std::vector<uint8_t> gSys;
static bool gInSys = false;

static void one(uint8_t b) {
  static uint8_t st = 0, d[2]; static int n = 0;
  if (b == 0xF0) { gInSys = true; gSys = {b}; return; }
  if (gInSys) {
    if (b != 0xF7) { if (b < 0x80) gSys.push_back(b); else if (b < 0xF8) gInSys = false; return; }
    gInSys = false;
    if (gSys.size() >= 76 && gSys[1] == 0x47 && gSys[4] >= 24 && gSys[4] <= 27) {
      std::string t;
      for (size_t i = gSys.size() - 68; i < gSys.size(); ++i) t += gSys[i] >= 32 ? (char)gSys[i] : '#';
      gLine[gSys[4] - 24] = t;
    }
    if (gSys.size() >= 7 && gSys[1] == 0x47 && gSys[4] >= 28 && gSys[4] <= 31) gLine[gSys[4] - 28] = std::string(68, ' ');  // an empty line
    if (gSys.size() == 15 && gSys[1] == 0x47 && gSys[4] == 4) { ++gLights; gPads.push_back({gSys[7] + 36, Clock::now()}); }  // a pad in its exact colour
    return;
  }
  if (b >= 0xF8) return;
  if (b >= 0x80) { st = b; n = 0; return; }
  d[n++] = b;
  if (n < ((st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0 ? 1 : 2)) return;
  n = 0;
  if ((st & 0xF0) == 0x90 && d[0] >= 36 && d[0] < 100) { ++gLights; gPads.push_back({d[0], Clock::now()}); }
  if ((st & 0xF0) == 0xB0) ++gBtn[d[0]];
}
static void got(const MIDIPacketList* l, void*, void*) {
  std::lock_guard<std::mutex> g(gM);
  const MIDIPacket* p = &l->packet[0];
  for (UInt32 i = 0; i < l->numPackets; ++i) { for (int k = 0; k < p->length; ++k) one(p->data[k]); p = MIDIPacketNext(p); }
}

static MIDIEndpointRef gSrc = 0, gDst = 0;
static void send(uint8_t a, uint8_t b, uint8_t c) {
  MIDIPacketList l;
  MIDIPacket* p = MIDIPacketListInit(&l);
  const Byte m[3] = {a, b, c};
  MIDIPacketListAdd(&l, sizeof l, p, 0, 3, m);
  MIDIReceived(gSrc, &l);
}
static void ms(double x) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(x)); }
static void press(int cc) { send(0xB0, (uint8_t)cc, 127); ms(40); send(0xB0, (uint8_t)cc, 0); ms(60); }
static std::string screen() { std::lock_guard<std::mutex> g(gM); return gLine[0] + "|" + gLine[1] + "|" + gLine[2] + "|" + gLine[3]; }
static void show(const char* when) { std::lock_guard<std::mutex> g(gM); std::printf("  screen, %s\n", when); for (auto& l : gLine) std::printf("    [%s]\n", l.c_str()); }
static bool until(const std::function<bool()>& f, double sec) { const auto t = Clock::now(); while (!f()) { if (std::chrono::duration<double>(Clock::now() - t).count() > sec) return false; ms(5); } return true; }
static bool says(const std::string& w, double sec) { return until([&] { return screen().find(w) != std::string::npos; }, sec); }
static bool moves(int cc) {  // its light goes down and up with the beat
  long was; { std::lock_guard<std::mutex> g(gM); was = gBtn[cc]; }
  ms(2500);
  std::lock_guard<std::mutex> g(gM);
  return gBtn[cc] - was > 2;
}
static bool gAll = true;
static bool need(bool c, const std::string& w) { std::printf("%s %s\n", c ? "ok  " : "FAIL", w.c_str()); std::fflush(stdout); gAll &= c; return c; }

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  MIDIClientRef client = 0;
  if (MIDIClientCreate(CFSTR("push check"), nullptr, nullptr, &client) || MIDISourceCreate(client, CFSTR("Ableton Push Live Port"), &gSrc) ||
      MIDIDestinationCreate(client, CFSTR("Ableton Push Live Port"), got, nullptr, &gDst)) { std::printf("FAIL no MIDI ports\n"); return 1; }
  for (auto e : {gSrc, gDst}) MIDIObjectSetStringProperty(e, kMIDIPropertyManufacturer, CFSTR("Ableton"));
  setenv("FN_TEST_PORTS", "1", 1);
  pid_t pid = 0;
  char* args[] = {argv[1], nullptr};
  if (posix_spawn(&pid, argv[1], nullptr, nullptr, args, environ)) { std::printf("FAIL the app does not start\n"); return 1; }
  auto lives = [&] { int r = 0; return waitpid(pid, &r, WNOHANG) == 0; };
  auto end = [&] {
    if (lives()) { [[NSRunningApplication runningApplicationWithProcessIdentifier:pid] terminate]; if (!until([&] { return !lives(); }, 15)) { std::printf("  it did not quit by itself\n"); kill(pid, SIGKILL); } }
    return gAll ? 0 : 1;
  };
  need(until([] { std::lock_guard<std::mutex> g(gM); return !gLine[0].empty() && gLights >= 64; }, 60), "the app finds the Push: screen and pads come on");
  ms(5000);  // its first start: whatever opens over it
  show("after the start");
  send(0xB0, 49, 127); ms(40); press(59); send(0xB0, 49, 0);  // Shift + User
  if (!need(says("made", 5) && says("Learn", 1) && says("Stopped", 1), "Shift + User: the loop, Learn, Stopped")) { show("then"); return end(); }
  show("Shift + User");
  press(85);
  need(says("Bar 2 of 4", 6), "Play: the loop runs (it needs the sound card's callbacks)");
  // plays along: four pads, one on each beat, for two rounds of the loop
  std::vector<double> lit;
  auto beats = [&](int n, int first, int kinds) {
    auto next = Clock::now();
    for (int i = 0; i < n; ++i) {
      std::this_thread::sleep_until(next);
      next += std::chrono::milliseconds(500);
      const int note = first + i % kinds;
      const auto t = Clock::now();
      { std::lock_guard<std::mutex> g(gM); gPads.clear(); }
      send(0x90, (uint8_t)note, 100);
      if (until([&] { std::lock_guard<std::mutex> g(gM); return std::any_of(gPads.begin(), gPads.end(), [&](auto& p) { return p.first == note; }); }, .3))
        lit.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t).count());
      send(0x80, (uint8_t)note, 0);
    }
  };
  beats(32, 36, 4);
  need(says("Row of 4", 3), "played along: the shape and its sound are on the screen");
  need(moves(85) && moves(86), "Learn: Play and Record move with the beat");
  show("Learn");
  if (!lit.empty()) { std::sort(lit.begin(), lit.end()); std::printf("  a hit is answered by its pad's light: %zu of 32, middle %.0f ms, slowest %.0f ms\n", lit.size(), lit[lit.size() / 2], lit.back()); }
  press(86);
  need(!moves(86) && moves(85), "Record: Perform (its light stands still)");
  long was; { std::lock_guard<std::mutex> g(gM); was = gLights; }
  const auto t0 = Clock::now();
  beats(16, 36, 4);
  beats(8, 44, 4);  // free pads: variations
  { std::lock_guard<std::mutex> g(gM); std::printf("  %.0f lights a second while playing\n", (double)(gLights - was) / std::chrono::duration<double>(Clock::now() - t0).count()); }
  show("Perform");
  for (int i = 0; i < 20; ++i) { send(0xB0, 71, 1); ms(10); }  // the first dial, then the button under it
  show("a dial turned");
  press(20);
  ms(300);
  need(lives(), "dials and their buttons: it goes on");
  [[NSRunningApplication runningApplicationWithProcessIdentifier:pid] hide];
  ms(1500);
  { std::lock_guard<std::mutex> g(gM); was = gLights; }
  beats(8, 36, 4);
  { std::lock_guard<std::mutex> g(gM); need(gLights - was > 8, "with its window hidden the lights go on (" + std::to_string(gLights - was) + " in 4 s)"); }
  press(85);
  ms(500);
  need(!moves(85), "Play again: it stops");
  press(59);
  need(until([&] { return screen().find("Row of 4") == std::string::npos; }, 4), "User: back to the Push as before");
  show("the end");
  need(lives(), "the app still runs");
  return end();
}
