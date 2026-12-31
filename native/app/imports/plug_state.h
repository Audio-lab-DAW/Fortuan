// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native: the settings of plug-ins as other apps keep them in their files, as the parts the plug-in itself wrote.
#pragma once
#include <string>

#include "imports/foreign.h"

namespace fn::imports {

// a saved preset file, by what it starts with: .vstpreset, .clap-preset, .fxb / .fxp (VST2). Fills d's plugState and
// plugControl, and its plugId when the file names one the device did not
void readPlugState(const std::string& file, FDevice& d);

// VST2: the four letters of a plug-in as a number ("1483109208"), 0 = none
uint32_t vst2Code(const std::string& id);
// a VST2 plug-in's bare settings (what the plug-in handed out as one block) as an .fxb
std::string vst2Bank(uint32_t code, uint32_t version, const std::string& chunk);
// a plug-in that went from VST2 to VST3 keeps its four letters in its VST3 class id ("VST" + letters + name): does this
// one (32 hex digits) belong to that VST2 plug-in?
bool vst3Follows(const std::string& vst3Hex, uint32_t code);
// an .fxb or .fxp as such a VST3 takes it in its own state (Steinberg's "VstW" envelope)
std::string vst2ForVst3(const std::string& bank);

}  // namespace fn::imports
