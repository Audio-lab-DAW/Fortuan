// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Bridge, Fortuan's half: a sound card that is another DAW (common/daw_proto.h, the plug-in: native/bridge).
// Each system's device layer hands the calls for this one device to here, as wasapi.cpp does for ASIO.
#pragma once
#include "coreaudio.h"
#include "daw_proto.h"

namespace al::daw {

constexpr uint32_t DEVICE = 0xC0A0DA77u;
constexpr const char* UID = "fortuan-bridge";
constexpr const char* NAME = "Fortuan Bridge (other DAW)";
inline bool owns(uint32_t dev) { return dev == DEVICE; }

DeviceInfo info();
bool listed();   // in the list of outputs: only while a plug-in in another DAW is there, or Fortuan plays through it
bool startOut(OutputStream* s, std::string& err);
void stopOut(OutputStream* s);
bool startIn(InputStream* s, std::string& err);
void stopIn(InputStream* s);
void watch(WatchFn f, void* user);   // told "rate" when the other DAW runs at another rate

// the app's side. `changed` is called on a thread of the bridge: a plug-in came or went, the DAW's transport or tempo
// changed, or MIDI waits (takeMidi). Null: not told. Set once, early: it starts the listening thread (which sleeps).
struct State { bool there = false, playing = false; double bpm = 0, beat = 0, rate = 0; uint32_t block = 0; };
State state();
void listen(void (*changed)(void*), void* user);
void midiHook(void (*heard)(void*, const uint8_t*, int), void* user);   // on the sound thread, before the block is made
void sendMidi(const uint8_t* b, int n);                                  // Fortuan to the DAW
// the engine's side, on the sound thread before each piece of a block is made: where the DAW stands at its first frame
void transportHook(void (*at)(const Block&));
void setLead(uint32_t frames);
}  // namespace al::daw
