// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a .dawproject (DAWproject 1.0, the open exchange format of Bitwig Studio, Cubase, Studio One and
// others: a ZIP with project.xml and the sounds) into the neutral project of foreign.h. rest/dawproject.* writes one.
// What is read: tempo with its changes, time signatures, markers, tracks (notes, audio, both), groups, returns, outputs and
// sends with their levels and automation, clips (inside clips, by reference, in beats or seconds), notes with their slides,
// pressure and timbre, pedal, bend and other controllers, recordings with warp markers, fades, gain and transpose, the clip
// launcher, plug-ins with their saved settings and automation, the format's own EQ, compressor, gate and limiter.
#pragma once
#include <string>

#include "imports/foreign.h"

namespace fn::imports {

bool isDawproject(const std::string& path);  // by its name: .dawproject
// deep false: only what a list of its tracks needs (no notes, no sounds unpacked, no settings of plug-ins)
bool readDawproject(const std::string& path, Project& out, std::string& err, bool deep = true);
// a VST3 plug-in's preset file (.vstpreset) from its two parts, and back; id = its class id as 32 hex digits
std::string vstPreset(const std::string& id, const std::string& sound, const std::string& window);
bool readVstPreset(const std::string& file, std::string& id, std::string& sound, std::string& window);

}  // namespace fn::imports
