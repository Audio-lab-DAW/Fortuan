// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// What is played live on a track, on its way into the engine's live queue (thal::live): the one shape for keys, pads, wheels and fingers.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace fn::song {

struct LiveEvent {
  // Finger*: one finger of an MPE controller, ch 0..15: only its own note moves. The rest are the whole track's
  enum Kind : uint8_t {
    On, Off, Cc, Bend, Press, FingerOn, FingerOff, FingerBend, FingerPress, FingerSlide, MagnetBypass, VoicingOn, VoicingOff
  } kind = On;
  int a = 0;       // the pitch, or the controller's number
  float v = 0;     // 0..1; Bend -1..1, FingerBend in semitones
  int ch = 0;
  double in = 0;   // seconds from now until it sounds (an arpeggiator knows its next note early)
  uint32_t player = 0; // local MIDI input identity, zero for events with no player
};
using LiveSink = std::function<void(const std::string& track, const LiveEvent&)>;  // from any thread

inline constexpr uint32_t playerId(std::string_view input) {
  uint32_t id = 2166136261u;
  for (unsigned char c : input) id = (id ^ c) * 16777619u;
  return input.empty() ? 0 : id ? id : 1;
}
inline constexpr uint32_t computerPlayer = playerId("keys"); // QuickKeys' direct input

// The UI fallback tags the same input as DirectNotes, including MPE and Push.
inline thread_local uint32_t livePlayer = 0;
struct PlayingFrom {
  explicit PlayingFrom(uint32_t player) : before(livePlayer) { livePlayer = player; }
  ~PlayingFrom() { livePlayer = before; }
  uint32_t before;
};

}  // namespace fn::song
