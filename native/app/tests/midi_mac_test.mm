// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: how evenly MIDI leaves a Mac. A clock at 125 bpm goes to a MIDI destination of this program, first the way it went until
// 1.871 (a thread that looks every half millisecond sends what is due), then with its times handed to Core MIDI (MidiSystem::sendAt).
// Prints how far each message was from its moment; fails when messages are lost, or when handing over is the worse of the two.
#include <CoreMIDI/CoreMIDI.h>
#include <Foundation/Foundation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

#include "ctl/ump.h"

using namespace fn::ctl;
static std::mutex gM;
static std::vector<int64_t> gCame;
static void came(const MIDIPacketList* l, void*, void*) {
  const int64_t now = midiNowNs();
  std::lock_guard<std::mutex> g(gM);
  for (UInt32 i = 0; i < l->numPackets; ++i) gCame.push_back(now);
}
struct Result { size_t n = 0; double middle = 0, spread = 0, worst = 0; };  // milliseconds; spread and worst from the middle one

static Result run(MidiSystem& M, const std::string& out, bool early) {
  constexpr int kN = 240;
  constexpr int64_t kStep = 20000000, kEven = 1000000;
  { std::lock_guard<std::mutex> g(gM); gCame.clear(); }
  const int64_t t0 = midiNowNs() + 50000000;
  const uint8_t tick = 0xF8;
  for (int i = 0; i < kN;) {
    // as the engine does: stamped in blocks of 512 at 48 kHz, known when the block begins
    const int64_t block = 10666667, at = t0 + i * kStep, known = t0 + (at - t0) / block * block;
    if (early ? midiNowNs() >= known : midiNowNs() + 300000 >= std::max(known, at)) {
      if (early ? !M.sendAt(out, &tick, 1, at + kEven) : !M.send(out, &tick, 1)) return {};
      ++i;
      continue;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  std::lock_guard<std::mutex> g(gM);
  Result r;
  r.n = gCame.size();
  if (r.n != kN) return r;
  std::vector<double> off;
  for (int i = 0; i < kN; ++i) off.push_back((double)(gCame[(size_t)i] - t0 - i * kStep) * 1e-6);
  std::sort(off.begin(), off.end());
  r.middle = off[kN / 2];
  for (double& d : off) d = std::fabs(d - r.middle);
  std::sort(off.begin(), off.end());
  r.spread = off[kN * 95 / 100];
  r.worst = off.back();
  return r;
}

int main() {
  auto M = makePlatformMidi();
  MIDIClientRef client = 0;
  MIDIEndpointRef dest = 0;
  if (!M->error().empty() || MIDIClientCreate(CFSTR("Fortuan MIDI test"), nullptr, nullptr, &client) != noErr || MIDIDestinationCreate(client, CFSTR("Fortuan test in"), &came, nullptr, &dest) != noErr) {
    std::printf("no Core MIDI on this machine: nothing measured (%s)\n", M->error().c_str());
    return 0;
  }
  std::string out;
  for (auto& p : M->ports()) if (!p.input && p.name.find("Fortuan test in") != std::string::npos) out = p.id;
  if (out.empty() || !M->open(out)) { std::printf("FAIL the test's own destination is not listed\n"); return 1; }
  int bad = 0;
  {  // our own port "Fortuan": listed once each way, and what another program sends there arrives
    int ins = 0, outs = 0;
    for (auto& p : M->ports()) if (p.name == "Fortuan") ++(p.input ? ins : outs);
    int got = 0;
    M->onMessage = [&](const std::string& id, const uint8_t*, size_t) { if (id == "in:self") ++got; };
    MIDIEndpointRef ours = 0;
    for (ItemCount i = 0; i < MIDIGetNumberOfDestinations(); ++i) {
      CFStringRef n = nullptr;
      if (MIDIObjectGetStringProperty(MIDIGetDestination(i), kMIDIPropertyName, &n) != noErr || !n) continue;
      if (CFStringCompare(n, CFSTR("Fortuan"), 0) == kCFCompareEqualTo) ours = MIDIGetDestination(i);
      CFRelease(n);
    }
    MIDIPortRef port = 0;
    MIDIOutputPortCreate(client, CFSTR("test out"), &port);
    if (M->open("in:self") && ours) {
      Byte buf[64]; auto* pl = (MIDIPacketList*)buf;
      MIDIPacket* pk = MIDIPacketListInit(pl);
      const Byte note[3] = {0x90, 60, 100};
      MIDIPacketListAdd(pl, sizeof buf, pk, 0, 3, note);
      MIDISend(port, ours, pl);
      for (int i = 0; i < 100 && !got; ++i) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, false);
    }
    M->onMessage = nullptr;
    const bool ok = ins == 1 && outs == 1 && got == 1;
    std::printf("%s the port Fortuan: %d in, %d out, %d note came\n", ok ? "ok  " : "FAIL", ins, outs, got);
    if (!ok) ++bad;
  }
  Result was[3], is[3];
  for (int k = 0; k < 3; ++k) {
    was[k] = run(*M, out, false);
    is[k] = run(*M, out, true);
    std::printf("sent when due: %zu came, 95 %% within %.3f ms, worst %.3f   |   handed over: %zu came, 95 %% within %.3f ms, worst %.3f, middle %.3f\n",
                was[k].n, was[k].spread, was[k].worst, is[k].n, is[k].spread, is[k].worst, is[k].middle);
    if (was[k].n != 240 || is[k].n != 240) ++bad;
  }
  auto mid = [](Result* r) { double v[3] = {r[0].spread, r[1].spread, r[2].spread}; std::sort(v, v + 3); return v[1]; };
  if (bad || mid(is) > mid(was)) { std::printf("FAIL %s\n", bad ? "messages were lost" : "handing over is not steadier"); return 1; }
  std::printf("ok   steadier: 95 %% within %.3f ms, was %.3f\n", mid(is), mid(was));
  return 0;
}
