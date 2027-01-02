// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads an Ableton Live Set (.als, Live 8 to 12) into the neutral project of foreign.h.
// An .als is gzip of one XML document. What is read: tempo with its changes, time signature, locators, scenes, the loop,
// tracks (MIDI, audio, groups, returns) with volume, pan, mute, sends and their automation, clips of the arrangement and
// of the launcher (notes; recordings with warp markers, warp mode, loop, fades, gain, transpose), every device with all its
// numbers, racks with their chains, the sounds of Simpler / Sampler / Drum Rack, plug-ins with their saved settings.
// Sounds are looked for where the file says, then beside the set, then by name anywhere in the set's project folder.
#pragma once
#include <string>

#include "imports/foreign.h"

namespace fn::imports {

bool isAbletonSet(const std::string& path);  // by its name: .als
// deep false: only what a list of its tracks needs (no notes, no devices' numbers, no sound search)
bool readAbleton(const std::string& path, Project& out, std::string& err, bool deep = true);
// the XML inside (tests and tools)
bool abletonXml(const std::string& path, std::string& xml, std::string& err);
uint32_t abletonColor(int index);  // Live's 70 clip and track colours, 0xAARRGGBB
void fixAbletonGroups(Project& p);  // break an invalid parent link in each group cycle

}  // namespace fn::imports
