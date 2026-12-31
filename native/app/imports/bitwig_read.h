// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: reads a Bitwig Studio project (.bwproject) into the neutral project of foreign.h.
// The file: a header, then a tree of numbered objects (a class and its fields, each field with its type), and at the end a
// ZIP with the saved settings of the plug-ins. Every value names its own type, so a version that adds fields still reads:
// what is not known is passed over. docs/imports/README.md lists the classes and fields this reader uses.
// What is read: tempo with its automation, time signature, cue markers, tracks in their groups, effect tracks, levels, pan,
// mute, solo, sends and their automation (also automation clips), note and audio clips with loops, fades and warp markers,
// the clip launcher, plug-ins with their saved settings and automation, Bitwig's own devices with all their numbers and
// what sits inside them, the sounds of a Sampler.
#pragma once
#include <string>

#include "imports/foreign.h"

namespace fn::imports {

bool isBitwigProject(const std::string& path);  // by its name: .bwproject
// deep false: only what a list of its tracks needs (no notes, no sounds, no settings of plug-ins)
bool readBitwig(const std::string& path, Project& out, std::string& err, bool deep = true);

}  // namespace fn::imports
