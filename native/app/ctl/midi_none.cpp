// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (task NUI stage 12): no system MIDI on this platform yet (Linux, the browser build); tests use VirtualMidi.
#include "ctl/midi.h"

namespace fn::ctl {
std::unique_ptr<MidiSystem> makePlatformMidi() { return nullptr; }
}  // namespace fn::ctl
