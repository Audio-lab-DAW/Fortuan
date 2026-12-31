// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: MIDI 2.0. Reads Universal MIDI Packets (words of 32 bits, as Core MIDI and ALSA hand them over) into the messages the
// rest of the app knows: MIDI 1.0 bytes, so every controller, MIDI learn and the recorder work as before, with the fine value beside
// them (MidiFine), and what MIDI 1.0 has no message for, one note's own bend, slide and pitch, as a MidiNoteMove.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ctl/midi.h"

namespace fn::ctl {

struct MidiIn {  // one message, on its way from a system's MIDI thread to the app
  std::vector<uint8_t> b;  // empty: it is a move
  MidiFine fine;
  MidiNoteMove move;
  std::shared_ptr<const MidiSounded> sounded;  // the MIDI thread played it already
};

// The other way: one whole MIDI 1.0 message (a SysEx from F0 to F7) as packets of this group. Empty: not a message
std::vector<uint32_t> umpOf(const uint8_t* b, size_t n, int group);

class UmpReader {  // one for each input: a SysEx comes in pieces
 public:
  static size_t length(uint32_t first);  // the words of the packet that begins with this one
  void read(const uint32_t* words, size_t n, std::vector<MidiIn>& out);  // whole packets, as many as there are

 private:
  void voice(uint32_t a, uint32_t v, std::vector<MidiIn>& out);
  void sysex(uint32_t a, uint32_t b, std::vector<MidiIn>& out);
  std::vector<uint8_t> fSx[16];  // for each group
};

}  // namespace fn::ctl
